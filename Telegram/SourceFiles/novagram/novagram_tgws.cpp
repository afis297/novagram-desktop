/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_tgws.h"

#include "novagram/novagram_options.h"
#include "novagram/novagram_servers.h"
#include "core/application.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "mtproto/mtproto_proxy_data.h"
#include "base/random.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QSslSocket>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include <openssl/evp.h>
#include <openssl/sha.h>

#include <cstring>
#include <deque>

namespace Novagram::TgWs {
namespace {

constexpr auto kMaxLogLines = 120;
constexpr auto kConnectTimeoutMs = 7000;
constexpr auto kMaxBufferBytes = 8 * 1024 * 1024;

QString SanitizeHeaderHost(QString host) {
	host = host.trimmed();
	host.remove(u'\r');
	host.remove(u'\n');
	return host;
}

int ValidatedPort() {
	const int p = OptionTgWsProxyPort.value();
	return (p > 0 && p <= 65535) ? p : 1080;
}

QMutex gLogMutex;
std::deque<QString> gLogLines;
QMutex gCacheMutex;
QHash<int, QString> gLastGoodHostByDc;
std::atomic<bool> gAutoCheckRunning{false};

void Log(const QString &msg) {
	const auto ts = QDateTime::currentDateTime().toString(u"HH:mm:ss"_q);
	QMutexLocker lock(&gLogMutex);
	gLogLines.push_back(ts + u" "_q + msg);
	while (gLogLines.size() > kMaxLogLines) {
		gLogLines.pop_front();
	}
}

[[nodiscard]] QString LegacyHostForDc(int dc) {
	switch (dc) {
	case 1: return u"pluto.web.telegram.org"_q;
	case 2: return u"venus.web.telegram.org"_q;
	case 3: return u"aurora.web.telegram.org"_q;
	case 4: return u"vesta.web.telegram.org"_q;
	case 5: return u"flora.web.telegram.org"_q;
	default: return {};
	}
}

[[nodiscard]] QString DefaultDcIpForDc(int dc) {
	switch (dc) {
	case 1: return u"149.154.175.50"_q;
	case 2: return u"149.154.167.51"_q;
	case 3: return u"149.154.175.100"_q;
	case 4: return u"149.154.167.91"_q;
	case 5: return u"149.154.171.5"_q;
	case 203: return u"91.105.192.100"_q;
	default: return {};
	}
}

[[nodiscard]] int GuessDcFromIp(const QString &ip) {
	if (ip.startsWith(u"149.154.175.5"_q) || ip.startsWith(u"149.154.175.10"_q) || ip.startsWith(u"149.154.175.20"_q)) return 1;
	if (ip.startsWith(u"149.154.167.4"_q) || ip.startsWith(u"149.154.167.5"_q) || ip.startsWith(u"149.154.167.22"_q)) return 2;
	if (ip.startsWith(u"149.154.175.100"_q)) return 3;
	if (ip.startsWith(u"149.154.167.9"_q) || ip.startsWith(u"149.154.165."_q)) return 4;
	if (ip.startsWith(u"91.108.56."_q)) return 5;
	return 0;
}

[[nodiscard]] bool IsTelegramDcIp(const QString &ip) {
	if (GuessDcFromIp(ip) > 0 || ip == DefaultDcIpForDc(203)) {
		return true;
	}
	QHostAddress addr;
	if (!addr.setAddress(ip) || addr.protocol() != QAbstractSocket::IPv6Protocol) {
		return false;
	}
	return addr.isInSubnet(QHostAddress::parseSubnet(u"2001:b28:f23d::/48"_q))
		|| addr.isInSubnet(QHostAddress::parseSubnet(u"2001:b28:f23f::/48"_q))
		|| addr.isInSubnet(QHostAddress::parseSubnet(u"2001:67c:4e8::/48"_q));
}

struct DcMapResult {
	QHash<int, QString> dcIps;
	QString customDomain;
};

[[nodiscard]] DcMapResult ParseDcMap(const QString &raw) {
	DcMapResult res;
	const auto parts = raw.split(QRegularExpression(u"[,;\\s]+"_q), Qt::SkipEmptyParts);
	for (const auto &part : parts) {
		const auto idx = part.indexOf(':');
		if (idx <= 0 || idx >= part.size() - 1) continue;
		const auto k = part.left(idx).trimmed();
		const auto v = part.mid(idx + 1).trimmed();
		if (k.compare(u"domain"_q, Qt::CaseInsensitive) == 0) {
			res.customDomain = v;
		} else {
			bool ok = false;
			const int dc = k.toInt(&ok);
			if (ok && dc > 0) {
				res.dcIps.insert(dc, v);
			}
		}
	}
	return res;
}

constexpr auto kMtprotoSecretHex = "dd00000000000000000000000000000000";

[[nodiscard]] std::pair<int, bool> ExtractDcFromInitWithKey(
		const QByteArray &init,
		const unsigned char *key32,
		const unsigned char *iv16,
		unsigned char *outDec64 = nullptr) {
	if (init.size() < 64) return {0, false};
	const auto *raw = reinterpret_cast<const unsigned char*>(init.constData());
	unsigned char dec[64];
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) return {0, false};
	int outLen1 = 0, outLen2 = 0;
	bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_ctr(), nullptr, key32, iv16) == 1
		&& EVP_DecryptUpdate(ctx, dec, &outLen1, raw, 64) == 1
		&& EVP_DecryptFinal_ex(ctx, dec + outLen1, &outLen2) == 1;
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) return {0, false};

	if (outDec64) {
		std::memcpy(outDec64, dec, 64);
	}
	uint32_t tag = 0;
	std::memcpy(&tag, dec + 56, 4);
	if (tag == 0xefefefefU || tag == 0xeeeeeeeeU || tag == 0xddddddddU) {
		int16_t rawDc = 0;
		std::memcpy(&rawDc, dec + 60, 2);
		const int dc = std::abs(int(rawDc));
		if (dc >= 1 && dc <= 5) {
			return {dc, rawDc < 0};
		}
	}
	return {0, false};
}

[[nodiscard]] std::pair<int, bool> ExtractDcFromInit(const QByteArray &init) {
	if (init.size() < 64) return {0, false};
	const auto *raw = reinterpret_cast<const unsigned char*>(init.constData());
	return ExtractDcFromInitWithKey(init, raw + 8, raw + 40);
}

[[nodiscard]] QByteArray BuildMaskedWsFrame(
		const QByteArray &payload,
		uchar firstByte = 0x82) {
	QByteArray out;
	out.reserve(payload.size() + 14);
	out.append(char(firstByte));
	const uint64_t len = uint64_t(payload.size());
	if (len < 126) {
		out.append(char(0x80 | len));
	} else if (len <= 0xFFFF) {
		out.append(char(0x80 | 126));
		out.append(char((len >> 8) & 0xFF));
		out.append(char(len & 0xFF));
	} else {
		out.append(char(0x80 | 127));
		for (int shift = 56; shift >= 0; shift -= 8) {
			out.append(char((len >> shift) & 0xFF));
		}
	}
	unsigned char mask[4];
	base::RandomFill(bytes::make_span(mask, 4));
	out.append(reinterpret_cast<const char*>(mask), 4);
	const int baseOffset = out.size();
	out.resize(baseOffset + payload.size());
	const auto *src = payload.constData();
	auto *dst = out.data() + baseOffset;
	for (int i = 0; i < payload.size(); ++i) {
		dst[i] = char(static_cast<unsigned char>(src[i]) ^ mask[i & 3]);
	}
	return out;
}

[[nodiscard]] QByteArray ExpectedWsAccept(const QByteArray &wsKey) {
	const auto hash = QCryptographicHash::hash(
		wsKey + QByteArray("258EAFA5-E914-47DA-95CA-C5AB0DC85B11"),
		QCryptographicHash::Sha1);
	return hash.toBase64();
}

class WsBridgeSession final : public QObject {
public:
	explicit WsBridgeSession(QTcpSocket *client, QObject *parent = nullptr)
	: QObject(parent)
	, _client(client) {
		_client->setParent(this);
		_client->setSocketOption(QAbstractSocket::LowDelayOption, 1);
		connect(_client, &QTcpSocket::readyRead, this, &WsBridgeSession::onClientData);
		connect(_client, &QTcpSocket::disconnected, this, &WsBridgeSession::closeAll);
		connect(_client, &QTcpSocket::errorOccurred, this, &WsBridgeSession::closeAll);
	}

private:
	enum class State {
		SocksGreeting,
		SocksRequest,
		MtprotoInit,
		RelayingWs,
		RelayingTcp,
	};

	~WsBridgeSession() override {
		if (_cliDec) EVP_CIPHER_CTX_free(_cliDec);
		if (_cliEnc) EVP_CIPHER_CTX_free(_cliEnc);
		if (_wsEnc) EVP_CIPHER_CTX_free(_wsEnc);
		if (_wsDec) EVP_CIPHER_CTX_free(_wsDec);
	}

	static QByteArray TransformCtr(EVP_CIPHER_CTX *ctx, const QByteArray &in) {
		if (!ctx || in.isEmpty()) return in;
		QByteArray out(in.size(), Qt::Uninitialized);
		int outLen = 0;
		if (EVP_EncryptUpdate(
				ctx,
				reinterpret_cast<unsigned char*>(out.data()),
				&outLen,
				reinterpret_cast<const unsigned char*>(in.constData()),
				in.size()) != 1) {
			return {};
		}
		out.resize(outLen);
		return out;
	}

	bool setupMtprotoBridge(const QByteArray &init, QByteArray &outWsInit, int &outDc, bool &outMedia) {
		if (init.size() < 64) return false;
		const auto *raw = reinterpret_cast<const unsigned char*>(init.constData());
		unsigned char secret[16] = {0};

		unsigned char encShaInput[48];
		std::memcpy(encShaInput, raw + 8, 32);
		std::memcpy(encShaInput + 32, secret, 16);
		unsigned char cliDecKey[32];
		SHA256(encShaInput, 48, cliDecKey);

		unsigned char dec64[64];
		const auto [dc, isMedia] = ExtractDcFromInitWithKey(init, cliDecKey, raw + 40, dec64);
		if (dc <= 0) return false;

		unsigned char rev48[48];
		for (int i = 0; i < 48; ++i) {
			rev48[i] = raw[55 - i];
		}
		unsigned char decShaInput[48];
		std::memcpy(decShaInput, rev48, 32);
		std::memcpy(decShaInput + 32, secret, 16);
		unsigned char cliEncKey[32];
		SHA256(decShaInput, 48, cliEncKey);

		_cliDec = EVP_CIPHER_CTX_new();
		_cliEnc = EVP_CIPHER_CTX_new();
		_wsEnc = EVP_CIPHER_CTX_new();
		_wsDec = EVP_CIPHER_CTX_new();
		if (!_cliDec || !_cliEnc || !_wsEnc || !_wsDec) return false;

		unsigned char dummy[64];
		int outLen = 0;
		outWsInit = init;
		// Only the client->proxy direction (cliDec) and the proxy->Telegram
		// direction (wsEnc) are past the 64-byte init. Server->client streams
		// (wsDec, cliEnc) start at offset 0: the server does not prepend a
		// header to its replies.
		const bool ok = (EVP_EncryptInit_ex(_cliDec, EVP_aes_256_ctr(), nullptr, cliDecKey, raw + 40) == 1)
			&& (EVP_EncryptUpdate(_cliDec, dummy, &outLen, raw, 64) == 1)
			&& (EVP_EncryptInit_ex(_cliEnc, EVP_aes_256_ctr(), nullptr, cliEncKey, rev48 + 32) == 1)
			&& (EVP_EncryptInit_ex(_wsEnc, EVP_aes_256_ctr(), nullptr, raw + 8, raw + 40) == 1)
			&& (EVP_EncryptUpdate(_wsEnc, dummy, &outLen, dec64, 56) == 1)
			&& (EVP_EncryptUpdate(
				_wsEnc,
				reinterpret_cast<unsigned char*>(outWsInit.data()) + 56,
				&outLen,
				dec64 + 56,
				8) == 1)
			&& (EVP_EncryptInit_ex(_wsDec, EVP_aes_256_ctr(), nullptr, rev48, rev48 + 32) == 1);
		if (!ok) {
			return false;
		}

		_reencryptMtproto = true;
		outDc = dc;
		outMedia = isMedia;
		return true;
	}

	void closeAll() {
		if (_closed) return;
		_closed = true;
		if (_ws) {
			_ws->abort();
		}
		if (_directTcp) {
			_directTcp->abort();
		}
		if (_client) {
			_client->abort();
		}
		deleteLater();
	}

	void onClientData() {
		if (_closed) return;
		_inBuf.append(_client->readAll());
		processState();
	}

	void processState() {
		while (!_closed) {
			if (_state == State::SocksGreeting) {
				if (_inBuf.size() < 1) return;
				if (uchar(_inBuf[0]) != 0x05) {
					_state = State::MtprotoInit;
					continue;
				}
				if (_inBuf.size() < 2) return;
				const int nMethods = uchar(_inBuf[1]);
				// Random MTProto obfuscated2 init packets start with 0x05 ~1/256 of the time.
				if (nMethods <= 0 || nMethods > 16) {
					_state = State::MtprotoInit;
					continue;
				}
				if (_inBuf.size() < 2 + nMethods) return;
				bool hasNoAuth = false;
				for (int i = 0; i < nMethods; ++i) {
					if (uchar(_inBuf[2 + i]) == 0x00) {
						hasNoAuth = true;
						break;
					}
				}
				if (!hasNoAuth) {
					_state = State::MtprotoInit;
					continue;
				}
				_inBuf.remove(0, 2 + nMethods);
				_client->write("\x05\x00", 2);
				_state = State::SocksRequest;
			} else if (_state == State::SocksRequest) {
				if (_inBuf.size() < 4) return;
				if (uchar(_inBuf[0]) != 0x05 || uchar(_inBuf[1]) != 0x01) {
					_client->write("\x05\x07\x00\x01\x00\x00\x00\x00\x00\x00", 10);
					closeAll();
					return;
				}
				const int atyp = uchar(_inBuf[3]);
				int addrEnd = 4;
				QString host;
				if (atyp == 0x01) {
					if (_inBuf.size() < 10) return;
					host = QString::asprintf("%u.%u.%u.%u",
						uchar(_inBuf[4]), uchar(_inBuf[5]), uchar(_inBuf[6]), uchar(_inBuf[7]));
					addrEnd = 8;
				} else if (atyp == 0x03) {
					if (_inBuf.size() < 5) return;
					const int len = uchar(_inBuf[4]);
					if (_inBuf.size() < 5 + len + 2) return;
					host = QString::fromLatin1(_inBuf.constData() + 5, len);
					addrEnd = 5 + len;
				} else if (atyp == 0x04) {
					if (_inBuf.size() < 22) return;
					Q_IPV6ADDR addr6;
					std::memcpy(&addr6, _inBuf.constData() + 4, 16);
					host = QHostAddress(addr6).toString();
					addrEnd = 20;
				} else {
					closeAll();
					return;
				}
				_destHost = host;
				_destPort = (uchar(_inBuf[addrEnd]) << 8) | uchar(_inBuf[addrEnd + 1]);
				_inBuf.remove(0, addrEnd + 2);
				_client->write("\x05\x00\x00\x01\x00\x00\x00\x00\x00\x00", 10);
				_state = State::MtprotoInit;
			} else if (_state == State::MtprotoInit) {
				if (_inBuf.size() < 64) return;
				const QByteArray init = _inBuf.left(64);
				_inBuf.remove(0, 64);
				QByteArray wsInit;
				int dc = 0;
				bool isMedia = false;
				if (setupMtprotoBridge(init, wsInit, dc, isMedia)) {
					_dc = dc;
					_isMedia = isMedia;
					_pendingClientOut.append(wsInit);
					startWebSocketChain();
					return;
				}
				const auto [dcFromHdr, mediaFromHdr] = ExtractDcFromInit(init);
				dc = dcFromHdr;
				isMedia = mediaFromHdr;
				if (dc == 0) {
					dc = GuessDcFromIp(_destHost);
				}
				if (dc <= 0) {
					startDirectTcp(init);
					return;
				}
				_dc = dc;
				_isMedia = isMedia;
				_pendingClientOut.append(init);
				startWebSocketChain();
				return;
			} else if (_state == State::RelayingWs) {
				if (_inBuf.isEmpty()) return;
				const QByteArray outChunk = _reencryptMtproto
					? TransformCtr(_wsEnc, TransformCtr(_cliDec, _inBuf))
					: _inBuf;
				if (_wsHandshakeDone && _ws) {
					if (_ws->bytesToWrite() > kMaxBufferBytes) {
						closeAll();
						return;
					}
					_ws->write(BuildMaskedWsFrame(outChunk));
				} else {
					_pendingClientOut.append(outChunk);
					if (_pendingClientOut.size() > kMaxBufferBytes) {
						closeAll();
						return;
					}
				}
				_inBuf.clear();
				return;
			} else if (_state == State::RelayingTcp) {
				if (_inBuf.isEmpty()) return;
				if (_inBuf.size() > kMaxBufferBytes) {
					closeAll();
					return;
				}
				if (_directTcp && _directTcp->state() == QAbstractSocket::ConnectedState) {
					if (_directTcp->bytesToWrite() > kMaxBufferBytes) {
						closeAll();
						return;
					}
					_directTcp->write(_inBuf);
					_inBuf.clear();
				}
				return;
			}
		}
	}

	void startDirectTcp(const QByteArray &init) {
		if (!IsTelegramDcIp(_destHost)) {
			Log(u"Rejecting direct TCP relay to non-Telegram host %1:%2"_q
				.arg(_destHost)
				.arg(_destPort));
			closeAll();
			return;
		}
		_state = State::RelayingTcp;
		_directTcp = new QTcpSocket(this);
		_directTcp->setSocketOption(QAbstractSocket::LowDelayOption, 1);
		connect(_directTcp, &QTcpSocket::connected, this, [=] {
			if (_directTcp->bytesToWrite() > kMaxBufferBytes) {
				closeAll();
				return;
			}
			_directTcp->write(init);
			if (!_inBuf.isEmpty()) {
				if (_directTcp->bytesToWrite() + _inBuf.size() > kMaxBufferBytes) {
					closeAll();
					return;
				}
				_directTcp->write(_inBuf);
				_inBuf.clear();
			}
		});
		connect(_directTcp, &QTcpSocket::readyRead, this, [=] {
			if (_client && !_closed) {
				if (_client->bytesToWrite() > kMaxBufferBytes) {
					closeAll();
					return;
				}
				_client->write(_directTcp->readAll());
			}
		});
		connect(_directTcp, &QTcpSocket::disconnected, this, &WsBridgeSession::closeAll);
		connect(_directTcp, &QTcpSocket::errorOccurred, this, &WsBridgeSession::closeAll);
		_directTcp->connectToHost(_destHost, _destPort);
	}

	void startWebSocketChain() {
		_state = State::RelayingWs;
		const auto map = ParseDcMap(OptionTgWsDcMap.value());
		_mappedIp = map.dcIps.value(_dc);
		if (_mappedIp.isEmpty() && (_dc == 2 || _dc == 4)) {
			_mappedIp = u"149.154.167.220"_q;
		}
		_customDomain = map.customDomain;

		_candidates.clear();
		_workerDomains.clear();
		if (OptionCfWorkerEnabled.value()) {
			const auto workers = OptionCfWorkerDomains.value().split(
				QRegularExpression(u"[,;\\s]+"_q),
				Qt::SkipEmptyParts);
			for (const auto &w : workers) {
				const auto domain = w.trimmed();
				if (!domain.isEmpty()) {
					_candidates.push_back(domain);
					_workerDomains.push_back(domain);
				}
			}
		}
		if (OptionCfProxyEnabled.value()
				&& OptionCfProxyCustomDomain.value()
				&& !OptionCfProxyDomain.value().trimmed().isEmpty()) {
			_candidates.push_back(OptionCfProxyDomain.value().trimmed());
		}
		if (!_customDomain.isEmpty()) {
			_candidates.push_back(_customDomain);
		}
		if (_candidates.isEmpty()) {
			{
				QMutexLocker lock(&gCacheMutex);
				const auto cached = gLastGoodHostByDc.value(_dc);
				if (!cached.isEmpty()) _candidates.push_back(cached);
			}
			if (_isMedia) {
				_candidates.push_back(u"kws%1-1.web.telegram.org"_q.arg(_dc));
			}
			_candidates.push_back(u"kws%1.web.telegram.org"_q.arg(_dc));
			const auto legacy = LegacyHostForDc(_dc);
			if (!legacy.isEmpty()) _candidates.push_back(legacy);
		}
		_candidateIndex = 0;
		tryNextCandidate();
	}

	void tryNextCandidate() {
		if (_closed) return;
		while (_candidateIndex < _candidates.size()
				&& _candidates.indexOf(_candidates[_candidateIndex]) < _candidateIndex) {
			++_candidateIndex;
		}
		if (_candidateIndex >= _candidates.size()) {
			Log(u"DC%1: all WS candidates failed"_q.arg(_dc));
			closeAll();
			return;
		}
		const QString host = SanitizeHeaderHost(_candidates[_candidateIndex++]);
		if (host.isEmpty()) {
			tryNextCandidate();
			return;
		}
		_currentHost = host;
		_wsHandshakeDone = false;
		_wsBuf.clear();

		if (_ws) {
			_ws->disconnect(this);
			_ws->abort();
			_ws->deleteLater();
			_ws = nullptr;
		}

		_ws = new QSslSocket(this);
		_ws->setSocketOption(QAbstractSocket::LowDelayOption, 1);
		_ws->setPeerVerifyName(host);

		const QPointer<QSslSocket> wsGuard = _ws;
		auto *timer = new QTimer(_ws);
		timer->setSingleShot(true);
		connect(timer, &QTimer::timeout, _ws, [=] {
			if (wsGuard != _ws || _wsHandshakeDone || _closed) {
				return;
			}
			Log(u"DC%1 timeout %2"_q.arg(_dc).arg(host));
			tryNextCandidate();
		});
		timer->start(kConnectTimeoutMs);

		connect(_ws, &QSslSocket::encrypted, this, [=] {
			if (_closed) return;
			QByteArray keyBytes(16, Qt::Uninitialized);
			base::RandomFill(keyBytes.data(), keyBytes.size());
			const QByteArray wsKey = keyBytes.toBase64();
			_expectedAccept = ExpectedWsAccept(wsKey);
			const bool isTelegramWs = host.endsWith(u".web.telegram.org"_q, Qt::CaseInsensitive);
			const bool isWorker = _workerDomains.contains(host, Qt::CaseInsensitive);
			QString path;
			if (isTelegramWs) {
				path = u"/apiws"_q;
			} else if (isWorker) {
				const auto dst = DefaultDcIpForDc(_dc);
				path = u"/apiws?dst=%1&dc=%2"_q.arg(dst).arg(_dc);
			} else {
				path = u"/apiws?dc=%1"_q.arg(_dc);
			}
			QByteArray req;
			req += "GET " + path.toUtf8() + " HTTP/1.1\r\n";
			req += "Host: " + host.toUtf8() + "\r\n";
			req += "Upgrade: websocket\r\n";
			req += "Connection: Upgrade\r\n";
			req += "Sec-WebSocket-Key: " + wsKey + "\r\n";
			req += "Sec-WebSocket-Version: 13\r\n";
			req += "Sec-WebSocket-Protocol: binary\r\n";
			req += "Origin: https://web.telegram.org\r\n";
			req += "User-Agent: Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36\r\n\r\n";
			_ws->write(req);
		});
		connect(_ws, &QSslSocket::readyRead, this, &WsBridgeSession::onWsData);
		connect(_ws, &QSslSocket::errorOccurred, this, [=](QAbstractSocket::SocketError) {
			if (!_wsHandshakeDone && !_closed) {
				Log(u"DC%1 fail %2: %3"_q.arg(_dc).arg(host, _ws->errorString()));
				tryNextCandidate();
			} else {
				closeAll();
			}
		});
		connect(_ws, &QSslSocket::disconnected, this, [=] {
			if (!_wsHandshakeDone && !_closed) {
				tryNextCandidate();
			} else {
				closeAll();
			}
		});

		const bool isCustom = !host.endsWith(u".web.telegram.org"_q, Qt::CaseInsensitive);
		const QString connectTarget = (isCustom || _mappedIp.isEmpty()) ? host : _mappedIp;
		_ws->connectToHostEncrypted(connectTarget, 443, host);
	}

	void onWsData() {
		if (_closed || !_ws) return;
		_wsBuf.append(_ws->readAll());
		if (_wsBuf.size() > kMaxBufferBytes) {
			closeAll();
			return;
		}
		if (!_wsHandshakeDone) {
			const int hdrEnd = _wsBuf.indexOf("\r\n\r\n");
			if (hdrEnd < 0) return;
			const QByteArray hdr = _wsBuf.left(hdrEnd);
			bool acceptOk = hdr.toLower().startsWith("http/1.1 101");
			if (acceptOk) {
				acceptOk = false;
				for (const auto &rawLine : hdr.split('\n')) {
					const auto line = rawLine.trimmed();
					if (line.toLower().startsWith("sec-websocket-accept:")) {
						const auto val = line.mid(21).trimmed();
						if (val == _expectedAccept) {
							acceptOk = true;
						}
						break;
					}
				}
			}
			if (!acceptOk) {
				Log(u"DC%1 HTTP reject %2"_q.arg(_dc).arg(_currentHost));
				tryNextCandidate();
				return;
			}
			_wsBuf.remove(0, hdrEnd + 4);
			_wsHandshakeDone = true;
			if (_customDomain.isEmpty()) {
				QMutexLocker lock(&gCacheMutex);
				gLastGoodHostByDc.insert(_dc, _currentHost);
			}
			Log(u"DC%1%2 -> %3%4"_q
				.arg(_dc)
				.arg(_isMedia ? u"m"_q : QString())
				.arg(_currentHost)
				.arg(_mappedIp.isEmpty() ? QString() : u" (%1)"_q.arg(_mappedIp)));
			if (!_pendingClientOut.isEmpty()) {
				_ws->write(BuildMaskedWsFrame(_pendingClientOut));
				_pendingClientOut.clear();
			}
			if (!_inBuf.isEmpty()) {
				const QByteArray outChunk = _reencryptMtproto
					? TransformCtr(_wsEnc, TransformCtr(_cliDec, _inBuf))
					: _inBuf;
				_ws->write(BuildMaskedWsFrame(outChunk));
				_inBuf.clear();
			}
		}

		// Parse server -> client WebSocket frames
		int consumed = 0;
		const int total = _wsBuf.size();
		while (total - consumed >= 2) {
			const uchar b0 = uchar(_wsBuf[consumed]);
			const uchar b1 = uchar(_wsBuf[consumed + 1]);
			const int opcode = b0 & 0x0F;
			const bool masked = (b1 & 0x80) != 0;
			uint64_t payloadLen = b1 & 0x7F;
			int off = 2;
			if (payloadLen == 126) {
				if (total - consumed < 4) break;
				payloadLen = (uint64_t(uchar(_wsBuf[consumed + 2])) << 8)
					| uint64_t(uchar(_wsBuf[consumed + 3]));
				off = 4;
			} else if (payloadLen == 127) {
				if (total - consumed < 10) break;
				payloadLen = 0;
				for (int i = 0; i < 8; ++i) {
					payloadLen = (payloadLen << 8) | uint64_t(uchar(_wsBuf[consumed + 2 + i]));
				}
				off = 10;
			}
			if (masked) off += 4;
			if (payloadLen > uint64_t(kMaxBufferBytes)) {
				closeAll();
				return;
			}
			if (uint64_t(total - consumed) < uint64_t(off) + payloadLen) break;

			QByteArray payload = _wsBuf.mid(consumed + off, int(payloadLen));
			if (masked) {
				const char *m = _wsBuf.constData() + consumed + off - 4;
				for (int i = 0; i < payload.size(); ++i) {
					payload[i] = char(uchar(payload[i]) ^ uchar(m[i & 3]));
				}
			}
			consumed += off + int(payloadLen);

			if (opcode == 0x08) { // close
				int code = 0;
				QString reason;
				if (payload.size() >= 2) {
					code = (uchar(payload[0]) << 8) | uchar(payload[1]);
					reason = QString::fromUtf8(payload.mid(2));
				}
				Log(u"DC%1 WS closed host=%2 code=%3 reason=%4"_q
					.arg(_dc).arg(_currentHost).arg(code).arg(reason));
				closeAll();
				return;
			} else if (opcode == 0x09) { // ping -> pong
				_ws->write(BuildMaskedWsFrame(payload.left(125), 0x8A));
			} else if (opcode == 0x02 || opcode == 0x00) {
				if (_client && !_closed) {
					_client->write(_reencryptMtproto
						? TransformCtr(_cliEnc, TransformCtr(_wsDec, payload))
						: payload);
				}
			}
		}
		if (consumed > 0) {
			_wsBuf.remove(0, consumed);
			if (_wsBuf.isEmpty() && _wsBuf.capacity() > 65536) {
				_wsBuf.squeeze();
			}
		}
	}

	QPointer<QTcpSocket> _client;
	QPointer<QTcpSocket> _directTcp;
	QPointer<QSslSocket> _ws;
	State _state = State::SocksGreeting;
	QByteArray _inBuf;
	QByteArray _pendingClientOut;
	QByteArray _wsBuf;
	QString _destHost;
	quint16 _destPort = 0;
	int _dc = 0;
	bool _isMedia = false;
	QString _mappedIp;
	QString _customDomain;
	QStringList _candidates;
	QStringList _workerDomains;
	int _candidateIndex = 0;
	QString _currentHost;
	QByteArray _expectedAccept;
	bool _wsHandshakeDone = false;
	bool _closed = false;
	bool _reencryptMtproto = false;
	EVP_CIPHER_CTX *_cliDec = nullptr;
	EVP_CIPHER_CTX *_cliEnc = nullptr;
	EVP_CIPHER_CTX *_wsEnc = nullptr;
	EVP_CIPHER_CTX *_wsDec = nullptr;
};

QPointer<QTcpServer> gServer;
int gActivePort = 1080;

bool HasNonTelegramServerSelected() {
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (!Novagram::Servers::CurrentServerForAccount(account).isTelegram) {
			return true;
		}
	}
	return false;
}

} // namespace

bool Start() {
	if (gServer && gServer->isListening()) return true;
	const int port = ValidatedPort();
	gServer = new QTcpServer(&Core::App());
	QObject::connect(gServer, &QTcpServer::newConnection, gServer, [] {
		while (gServer && gServer->hasPendingConnections()) {
			if (auto *sock = gServer->nextPendingConnection()) {
				new WsBridgeSession(sock, gServer);
			}
		}
	});
	if (gServer->listen(QHostAddress::LocalHost, quint16(port))) {
		gActivePort = port;
		Log(u"started on 127.0.0.1:%1"_q.arg(port));
		return true;
	}
	Log(u"listen failed on %1: %2"_q.arg(port).arg(gServer->errorString()));
	gActivePort = 0;
	delete gServer;
	gServer = nullptr;
	return false;
}

void Stop() {
	if (gServer) {
		gServer->close();
		gServer->deleteLater();
		gServer = nullptr;
		Log(u"stopped"_q);
	}
}

void Restart() {
	Stop();
	if (OptionTgWsProxyEnabled.value()) {
		Start();
	}
}

bool IsRunning() {
	return gServer && gServer->isListening();
}

int ActivePort() {
	return gActivePort;
}

void ApplyProxyToTelegram(bool enable) {
	const int port = ValidatedPort();
	if (enable) {
		if (HasNonTelegramServerSelected()) {
			Log(u"built-in proxy is Telegram-only; skipped for self-hosted server"_q);
			return;
		}
		if (!Start()) {
			Log(u"proxy not applied because local listener failed to start"_q);
			return;
		}
		MTP::ProxyData proxy;
		proxy.type = MTP::ProxyData::Type::Mtproto;
		proxy.host = u"127.0.0.1"_q;
		proxy.port = uint16(gActivePort > 0 ? gActivePort : port);
		proxy.password = QString::fromLatin1(kMtprotoSecretHex);
		auto &proxies = Core::App().settings().proxy();
		auto list = proxies.list();
		bool found = false;
		for (const auto &p : list) {
			if (p.type == MTP::ProxyData::Type::Mtproto
					&& p.host == proxy.host
					&& p.port == proxy.port
					&& p.password == proxy.password) {
				found = true;
				break;
			}
		}
		if (!found) {
			list.push_back(proxy);
			proxies.setList(std::move(list));
		}
		Core::App().setCurrentProxy(proxy, MTP::ProxyData::Settings::Enabled);
	} else {
		const int prevPort = gActivePort;
		Stop();
		const auto &proxies = Core::App().settings().proxy();
		const auto cur = proxies.selected();
		if (proxies.isEnabled()
				&& (cur.type == MTP::ProxyData::Type::Mtproto || cur.type == MTP::ProxyData::Type::Socks5)
				&& cur.host == u"127.0.0.1"_q
				&& (cur.port == uint16(prevPort) || cur.port == uint16(port))) {
			Core::App().setCurrentProxy(MTP::ProxyData(), MTP::ProxyData::Settings::System);
		}
	}
}

void TestDomain(
		const QString &domain,
		Fn<void(bool ok, int ms, QString msg)> done) {
	const auto host = SanitizeHeaderHost(domain);
	if (host.isEmpty()) {
		if (done) done(false, -1, u"Укажите домен"_q);
		return;
	}
	auto *sock = new QSslSocket(&Core::App());
	auto timer = std::make_shared<QElapsedTimer>();
	timer->start();
	auto finished = std::make_shared<bool>(false);
	auto expectedAccept = std::make_shared<QByteArray>();
	auto respBuf = std::make_shared<QByteArray>();
	const auto finish = [=](bool ok, const QString &msg) {
		if (*finished) return;
		*finished = true;
		const int ms = int(timer->elapsed());
		sock->abort();
		sock->deleteLater();
		if (done) done(ok, ms, msg);
	};
	QTimer::singleShot(4500, sock, [=] {
		finish(false, u"Таймаут подключения"_q);
	});
	QObject::connect(sock, &QSslSocket::encrypted, sock, [=] {
		QByteArray keyBytes(16, Qt::Uninitialized);
		base::RandomFill(keyBytes.data(), keyBytes.size());
		const QByteArray wsKey = keyBytes.toBase64();
		*expectedAccept = ExpectedWsAccept(wsKey);
		QByteArray req;
		req += "GET /apiws?dc=2 HTTP/1.1\r\n";
		req += "Host: " + host.toUtf8() + "\r\n";
		req += "Upgrade: websocket\r\n";
		req += "Connection: Upgrade\r\n";
		req += "Sec-WebSocket-Key: " + wsKey + "\r\n";
		req += "Sec-WebSocket-Version: 13\r\n\r\n";
		sock->write(req);
	});
	QObject::connect(sock, &QSslSocket::readyRead, sock, [=] {
		respBuf->append(sock->readAll());
		if (respBuf->size() > 16 * 1024) {
			finish(false, u"Слишком большой заголовок ответа"_q);
			return;
		}
		const int hdrEnd = respBuf->indexOf("\r\n\r\n");
		if (hdrEnd < 0) {
			return;
		}
		const QByteArray hdr = respBuf->left(hdrEnd);
		const auto lines = hdr.split('\n');
		bool status101 = !lines.isEmpty() && lines.first().trimmed().toLower().startsWith("http/1.1 101");
		bool acceptOk = false;
		for (int i = 1; i < lines.size(); ++i) {
			const auto line = lines[i].trimmed();
			const int colon = line.indexOf(':');
			if (colon > 0 && line.left(colon).trimmed().toLower() == "sec-websocket-accept") {
				acceptOk = (line.mid(colon + 1).trimmed() == *expectedAccept);
				break;
			}
		}
		if (status101 && acceptOk) {
			finish(true, u"OK (%1 мс)"_q.arg(timer->elapsed()));
		} else {
			finish(false, u"Ответ не 101 WebSocket"_q);
		}
	});
	QObject::connect(sock, &QSslSocket::errorOccurred, sock, [=](QAbstractSocket::SocketError) {
		finish(false, sock->errorString());
	});
	sock->connectToHostEncrypted(host, 443, host);
}

void AutoEnableIfBlockedBeforeLogin() {
	if (OptionTgWsProxyEnabled.value() || Core::App().settings().proxy().isEnabled()) {
		return;
	}
	if (Core::App().maybePrimarySession() != nullptr) {
		return;
	}
	if (HasNonTelegramServerSelected()) {
		return;
	}
	if (gAutoCheckRunning.exchange(true)) {
		return;
	}
	// Async Qt socket probes parented to Core::App() cancel cleanly on app teardown.
	auto *probe = new QObject(&Core::App());
	auto checkDone = [probe](bool tgReachable, bool hasNet) {
		gAutoCheckRunning = false;
		if (!tgReachable && hasNet
				&& !OptionTgWsProxyEnabled.value()
				&& !Core::App().settings().proxy().isEnabled()
				&& !HasNonTelegramServerSelected()
				&& Core::App().maybePrimarySession() == nullptr) {
			OptionTgWsProxyEnabled.set(true);
			ApplyProxyToTelegram(true);
			Log(u"auto-enabled before login (Telegram DCs unreachable)"_q);
		}
		probe->deleteLater();
	};
	auto probeTcp = [probe](const QString &ip, quint16 port, int timeoutMs, Fn<void(bool)> cb) {
		auto *s = new QTcpSocket(probe);
		auto doneFlag = std::make_shared<bool>(false);
		auto finish = [=](bool ok) {
			if (*doneFlag) return;
			*doneFlag = true;
			s->abort();
			s->deleteLater();
			cb(ok);
		};
		QTimer::singleShot(timeoutMs, s, [=] { finish(false); });
		QObject::connect(s, &QTcpSocket::connected, s, [=] { finish(true); });
		QObject::connect(s, &QTcpSocket::errorOccurred, s, [=](QAbstractSocket::SocketError) { finish(false); });
		s->connectToHost(ip, port);
	};
	probeTcp(u"1.1.1.1"_q, 443, 2000, [=](bool hasNet) {
		if (!hasNet) {
			checkDone(true, false);
			return;
		}
		probeTcp(u"149.154.167.50"_q, 443, 2500, [=](bool dc2Ok) {
			if (dc2Ok) {
				checkDone(true, true);
				return;
			}
			probeTcp(u"149.154.175.50"_q, 443, 2500, [=](bool dc1Ok) {
				checkDone(dc1Ok, true);
			});
		});
	});
}

QString LogsText() {
	QMutexLocker lock(&gLogMutex);
	if (gLogLines.empty()) return u"Лог пуст."_q;
	QString out;
	for (const auto &line : gLogLines) {
		if (!out.isEmpty()) out += '\n';
		out += line;
	}
	return out;
}

void ClearLogs() {
	QMutexLocker lock(&gLogMutex);
	gLogLines.clear();
}

} // namespace Novagram::TgWs
