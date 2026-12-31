/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_scanner.h"
#include "novagram/novagram_paths.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "base/unixtime.h"
#include "mtproto/mtproto_dc_options.h"

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QHostInfo>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QTcpSocket>

#include <set>

namespace Novagram::Scanner {
namespace {

constexpr auto kThreeDaysSeconds = 3 * 86400;
constexpr auto kMaxConcurrentChecks = 32;
constexpr auto kMaxCandidates = 5000;
constexpr auto kCheckTimeoutMs = 2000;
constexpr size_t kAliveFlushBatchSize = 20;
QPointer<QObject> gScanScope;
std::vector<MTP::ProxyData> gPendingAlive;
std::set<QString> gKnownProxyKeys;

[[nodiscard]] bool IsDisallowedAddress(const QHostAddress &addr) {
	if (addr.isNull()
		|| addr.isLoopback()
		|| addr.isLinkLocal()
		|| addr.isMulticast()
		|| addr.isBroadcast()) {
		return true;
	}
	bool ok = false;
	const auto v4 = addr.toIPv4Address(&ok);
	if (ok) {
		const auto a = (v4 >> 24) & 0xFF;
		const auto b = (v4 >> 16) & 0xFF;
		return (a == 0)
			|| (a == 10)
			|| (a == 100 && b >= 64 && b <= 127)
			|| (a == 127)
			|| (a == 169 && b == 254)
			|| (a == 172 && b >= 16 && b <= 31)
			|| (a == 192 && b == 168);
	}
	const auto v6 = addr.toIPv6Address();
	return (v6[0] & 0xFE) == 0xFC; // fc00::/7 ULA
}

[[nodiscard]] bool IsDisallowedScannerHost(const QString &host) {
	if (host.compare(u"localhost"_q, Qt::CaseInsensitive) == 0
		|| host.endsWith(u".localhost"_q, Qt::CaseInsensitive)) {
		return true;
	}
	QHostAddress addr;
	if (!addr.setAddress(host)) {
		return false; // domain name (validated after DNS lookup)
	}
	return IsDisallowedAddress(addr);
}

QString SourcesFilePath() {
	return DataFilePath(u"novagram_scanner_sources.json"_q);
}

} // namespace

void PruneOldScannerProxies() {
	const auto now = base::unixtime::now();
	auto list = Core::App().settings().proxy().list();
	const auto wasCount = list.size();
	auto it = list.begin();
	while (it != list.end()) {
		// STRICT INVARIANT: User-created proxies (source == 0) MUST NEVER BE DELETED,
		// not even when they became invalid/unsupported: the user may still edit them.
		if (it->source == 0) {
			++it;
			continue;
		}

		// Clean up any corrupt/invalid scanner-created proxies
		if (!it->valid()
			|| (it->type == MTP::ProxyData::Type::Mtproto
				&& !MTP::DcOptions::ValidateSecret(it->secretFromMtprotoPassword()))) {
			it = list.erase(it);
			continue;
		}

		// Only scanner-created proxies (source == 1) are eligible for auto-pruning.
		if (it->source == 1) {
			if (it->type != MTP::ProxyData::Type::Mtproto) {
				Assert(it->source != 0);
				it = list.erase(it);
				continue;
			}
			if (it->lastCheck > 0 && (now - it->lastCheck > kThreeDaysSeconds)) {
				Assert(it->source != 0);
				it = list.erase(it);
				continue;
			}
		}
		++it;
	}

	if (list.size() != wasCount) {
		Core::App().settings().proxy().setList(std::move(list));
	}
}

[[nodiscard]] QString NormalizeHost(QString host) {
	host = host.trimmed().toLower();
	while (host.endsWith('.')) {
		host.chop(1);
	}
	return host;
}

void FlushPendingAlive() {
	if (gPendingAlive.empty()) {
		return;
	}
	auto batch = std::exchange(gPendingAlive, {});
	auto list = Core::App().settings().proxy().list();
	auto indexByKey = std::map<QString, size_t>();
	for (size_t i = 0; i < list.size(); ++i) {
		indexByKey.emplace(
			NormalizeHost(list[i].host) + u':' + QString::number(list[i].port),
			i);
	}
	bool changed = false;
	for (auto &aliveProxy : batch) {
		const auto key = NormalizeHost(aliveProxy.host) + u':' + QString::number(aliveProxy.port);
		if (const auto it = indexByKey.find(key); it != indexByKey.end()) {
			auto &existing = list[it->second];
			existing.lastPingMs = aliveProxy.lastPingMs;
			existing.lastCheck = aliveProxy.lastCheck;
			changed = true;
		} else {
			indexByKey.emplace(key, list.size());
			list.push_back(std::move(aliveProxy));
			changed = true;
		}
	}
	if (changed) {
		Core::App().settings().proxy().setList(std::move(list));
	}
}

int DeduplicateProxies() {
	auto list = Core::App().settings().proxy().list();
	if (list.empty()) {
		return 0;
	}
	const auto proxyKey = [](const MTP::ProxyData &p) {
		auto key = NormalizeHost(p.host)
			+ u':' + QString::number(p.port)
			+ u':' + QString::number(int(p.type));
		switch (p.type) {
		case MTP::ProxyData::Type::Mtproto:
			key += u':' + p.password;
			break;
		case MTP::ProxyData::Type::Socks5:
		case MTP::ProxyData::Type::Http:
			key += u':' + p.user + u':' + p.password;
			break;
		case MTP::ProxyData::Type::Web:
			key += u':' + p.webAddress();
			break;
		default:
			break;
		}
		return key;
	};
	const auto selected = Core::App().settings().proxy().selected();
	const auto selectedKey = selected ? proxyKey(selected) : QString();

	std::vector<MTP::ProxyData> deduped;
	deduped.reserve(list.size());
	std::map<QString, size_t> seen;
	int removedCount = 0;
	bool listModified = false;
	MTP::ProxyData newSelected = selected;

	for (auto p : list) {
		const auto normHost = NormalizeHost(p.host);
		if (normHost.isEmpty() || p.port == 0) {
			removedCount++;
			listModified = true;
			continue;
		}
		if (p.host.endsWith('.')) {
			while (p.host.endsWith('.')) {
				p.host.chop(1);
			}
			listModified = true;
		}

		const auto key = proxyKey(p);
		const auto it = seen.find(key);
		if (it == seen.end()) {
			seen[key] = deduped.size();
			if (key == selectedKey) {
				newSelected = p;
			}
			deduped.push_back(std::move(p));
		} else {
			removedCount++;
			listModified = true;
			auto &existing = deduped[it->second];
			const bool isCurrentSelected = (key == selectedKey);

			if (existing.source == 0 && p.source != 0) {
				continue;
			}
			if (p.source == 0 && existing.source != 0) {
				existing = std::move(p);
				if (isCurrentSelected) {
					newSelected = existing;
				}
				continue;
			}
			if (p.lastPingMs > 0 && (existing.lastPingMs <= 0 || p.lastPingMs < existing.lastPingMs)) {
				existing.lastPingMs = p.lastPingMs;
				existing.lastCheck = std::max(existing.lastCheck, p.lastCheck);
				if (!p.password.isEmpty()) {
					existing.password = p.password;
				}
			}
			if (isCurrentSelected) {
				newSelected = existing;
			}
		}
	}

	if (listModified) {
		Core::App().settings().proxy().setList(std::move(deduped));
		if (selected) {
			Core::App().settings().proxy().setSelected(newSelected);
		}
	}
	return removedCount;
}

Engine &Engine::Instance() {
	static Engine instance;
	return instance;
}

Engine::Engine() {
	loadSources();
}

Engine::~Engine() {
	stopScan();
}

void Engine::loadSources() {
	_sources.clear();
	auto file = QFile(SourcesFilePath());
	if (file.open(QIODevice::ReadOnly)) {
		const auto doc = QJsonDocument::fromJson(file.readAll());
		if (doc.isArray()) {
			for (const auto &val : doc.array()) {
				auto str = val.toString().trimmed();
				const auto lower = str.toLower();
				if (lower.contains(u"socks5"_q) || lower.contains(u"socks_list"_q) || lower.contains(u"/socks"_q)) {
					continue;
				}
				if (str == u"https://raw.githubusercontent.com/SoliSpirit/mtproto/master/all_proxies.txt"_q) {
					str = u"https://raw.githubusercontent.com/SoliSpirit/mtproto/refs/heads/master/all_proxies.txt"_q;
				}
				if (!str.isEmpty() && !_sources.contains(str)) {
					_sources.append(str);
				}
			}
		}
	}
	const auto kDefaultSources = {
		u"https://raw.githubusercontent.com/Grim1313/mtproto-for-telegram/refs/heads/master/all_proxies.txt"_q,
		u"https://raw.githubusercontent.com/SoliSpirit/mtproto/refs/heads/master/all_proxies.txt"_q,
		u"https://raw.githubusercontent.com/suryadev-sm/free-mtproto-proxy-list/master/proxies.txt"_q,
	};
	bool changed = false;
	for (const auto &def : kDefaultSources) {
		if (!_sources.contains(def)) {
			_sources.append(def);
			changed = true;
		}
	}
	if (changed) {
		saveSources();
	}
}

void Engine::saveSources() {
	const auto path = SourcesFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		auto arr = QJsonArray();
		for (const auto &s : _sources) {
			arr.append(s);
		}
		file.write(QJsonDocument(arr).toJson());
		file.commit();
	}
}

QStringList Engine::sources() const {
	return _sources;
}

bool Engine::addSource(const QString &url) {
	const auto trimmed = url.trimmed();
	const QUrl parsed(trimmed);
	const auto scheme = parsed.scheme().toLower();
	if (trimmed.isEmpty()
		|| scheme != u"https"_q
		|| parsed.host().isEmpty()
		|| _sources.contains(trimmed)) {
		return false;
	}
	_sources.append(trimmed);
	saveSources();
	return true;
}

bool Engine::removeSource(const QString &url) {
	const auto trimmed = url.trimmed();
	if (_sources.removeOne(trimmed)) {
		saveSources();
		return true;
	}
	return false;
}

bool Engine::isScanning() const {
	return _scanning;
}

void Engine::stopScan() {
	_scanning = false;
	++_scanGeneration;
	_candidates.clear();
	_currentCandidateIndex = 0;
	_activeSockets = 0;
	FlushPendingAlive();
	gKnownProxyKeys.clear();
	if (gScanScope) {
		delete gScanScope.data();
		gScanScope = nullptr;
	}
}

ScanStats Engine::stats() const {
	ScanStats s;
	const auto &list = Core::App().settings().proxy().list();
	s.totalProxies = list.size();
	const auto now = base::unixtime::now();
	for (const auto &p : list) {
		if (p.source == 0) {
			s.userProxies++;
		} else if (p.source == 1) {
			s.scannerProxies++;
			if (p.lastCheck > 0 && (now - p.lastCheck > kThreeDaysSeconds)) {
				s.deadScannerProxies++;
			}
		}
	}
	s.activeChecks = _activeSockets;
	s.isScanning = _scanning;
	return s;
}

void Engine::startScan(
		std::function<void(const QString &log)> onLog,
		std::function<void(int aliveFound, int totalTested)> onDone) {
	if (_scanning) {
		if (onLog) onLog(u"Сканирование уже выполняется."_q);
		return;
	}

	DeduplicateProxies();
	PruneOldScannerProxies();

	_onLog = std::move(onLog);
	_onDone = std::move(onDone);
	_scanning = true;
	++_scanGeneration;
	_candidates.clear();
	_currentCandidateIndex = 0;
	_activeSockets = 0;
	_aliveFound = 0;
	_totalTested = 0;
	gPendingAlive.clear();
	gKnownProxyKeys.clear();
	for (const auto &existing : Core::App().settings().proxy().list()) {
		gKnownProxyKeys.insert(
			NormalizeHost(existing.host) + u':' + QString::number(existing.port));
	}

	if (_onLog) {
		_onLog(u"Запуск сканирования MTProto-прокси..."_q);
		_onLog(u"Запрос источников (%1)..."_q.arg(_sources.size()));
	}

	fetchNextSource();
}

void Engine::fetchNextSource() {
	if (!_scanning) return;

	const auto generation = _scanGeneration;
	if (!gScanScope) {
		gScanScope = new QObject();
	}
	auto nam = new QNetworkAccessManager(gScanScope.data());
	auto pendingCount = std::make_shared<int>(_sources.size());

	if (_sources.isEmpty()) {
		if (_onLog) _onLog(u"Нет доступных источников для сканирования."_q);
		stopScan();
		if (_onDone) _onDone(0, 0);
		nam->deleteLater();
		return;
	}

	for (const auto &srcUrl : _sources) {
		const QUrl parsed(srcUrl);
		const auto scheme = parsed.scheme().toLower();
		if (scheme != u"https"_q) {
			(*pendingCount)--;
			if (*pendingCount <= 0) {
				nam->deleteLater();
				if (_scanning && generation == _scanGeneration && _candidates.empty()) {
					stopScan();
					if (_onDone) _onDone(0, 0);
				}
			}
			continue;
		}
		auto req = QNetworkRequest(parsed);
		req.setTransferTimeout(15000);
		auto reply = nam->get(req);
		QObject::connect(reply, &QNetworkReply::finished, [=]() {
			reply->deleteLater();
			if (_scanning && generation == _scanGeneration) {
				if (reply->error() == QNetworkReply::NoError) {
					const auto raw = reply->read(8 * 1024 * 1024);
					processSourceContent(QString::fromUtf8(raw));
				} else if (_onLog) {
					_onLog(u"Ошибка загрузки %1: %2"_q.arg(srcUrl, reply->errorString()));
				}
			}

			(*pendingCount)--;
			if (*pendingCount <= 0) {
				nam->deleteLater();
				if (!_scanning || generation != _scanGeneration) {
					return;
				}
				if (_candidates.empty()) {
					if (_onLog) _onLog(u"В источниках не найдено MTProto-прокси."_q);
					stopScan();
					if (_onDone) _onDone(0, 0);
					return;
				}

				if (_onLog) {
					_onLog(u"Найдено кандидатов: %1. Проверка доступности..."_q.arg(_candidates.size()));
				}

				const auto initialCount = std::min(
					kMaxConcurrentChecks,
					int(_candidates.size()));
				_currentCandidateIndex = initialCount;
				for (int i = 0; i < initialCount; ++i) {
					testCandidate(_candidates[i]);
				}
			}
		});
	}
}

void Engine::processSourceContent(const QString &content) {
	// Parse tg://proxy?server=...&port=...&secret=...
	static const auto kRegexTg = QRegularExpression(
		u"(?:tg://proxy\\?|https://t.me/proxy\\?)([^\\s\"'<>]+)"_q);

	auto seenKeys = std::set<QString>();
	for (const auto &c : _candidates) {
		seenKeys.insert(NormalizeHost(c.host) + u':' + QString::number(c.port));
	}
	const auto addCandidate = [&](const QString &server, uint port, const QString &secret) {
		if (_candidates.size() >= kMaxCandidates) {
			return;
		}
		const auto norm = NormalizeHost(server);
		if (norm.isEmpty() || port == 0 || port > 65535 || IsDisallowedScannerHost(norm)) {
			return;
		}
		const auto key = norm + u':' + QString::number(port);
		if (!seenKeys.emplace(key).second) {
			return;
		}
		MTP::ProxyData p;
		p.type = MTP::ProxyData::Type::Mtproto;
		p.host = server;
		p.port = uint16(port);
		p.password = secret;
		p.source = 1; // Scanner
		if (!p.valid() || !MTP::DcOptions::ValidateSecret(p.secretFromMtprotoPassword())) {
			return;
		}
		_candidates.push_back(std::move(p));
	};

	auto matchIt = kRegexTg.globalMatch(content);
	while (matchIt.hasNext() && _candidates.size() < kMaxCandidates) {
		const auto match = matchIt.next();
		const auto queryStr = match.captured(1);
		const auto query = QUrlQuery(queryStr);
		const auto server = NormalizeHost(query.queryItemValue(u"server"_q));
		const auto port = query.queryItemValue(u"port"_q).toUInt();
		const auto secret = (query.hasQueryItem(u"secret"_q)
			? query.queryItemValue(u"secret"_q)
			: query.queryItemValue(u"password"_q)).trimmed();
		addCandidate(server, port, secret);
	}

	// Also parse host:port:secret format
	static const auto kRegexDirect = QRegularExpression(
		u"([a-zA-Z0-9.-]+):(\\d{2,5}):([a-zA-Z0-9_-]{22,})"_q);
	auto dirIt = kRegexDirect.globalMatch(content);
	while (dirIt.hasNext() && _candidates.size() < kMaxCandidates) {
		const auto match = dirIt.next();
		const auto server = NormalizeHost(match.captured(1));
		const auto port = match.captured(2).toUInt();
		const auto secret = match.captured(3).trimmed();
		addCandidate(server, port, secret);
	}
}

void Engine::testCandidate(const MTP::ProxyData &proxy) {
	if (!_scanning) return;

	const auto generation = _scanGeneration;
	_activeSockets++;
	if (!gScanScope) {
		gScanScope = new QObject();
	}
	auto socket = new QTcpSocket(gScanScope.data());
	auto timer = new QTimer(gScanScope.data());
	timer->setSingleShot(true);

	auto elapsed = std::make_shared<QElapsedTimer>();
	elapsed->start();
	auto settled = std::make_shared<bool>(false);

	auto lookupId = std::make_shared<int>(-1);
	auto cleanup = [=]() {
		if (*settled) return false;
		*settled = true;
		if (*lookupId >= 0) {
			QHostInfo::abortHostLookup(*lookupId);
			*lookupId = -1;
		}
		timer->stop();
		timer->disconnect();
		timer->deleteLater();
		socket->disconnect();
		socket->abort();
		socket->deleteLater();
		return true;
	};

	auto proceedNext = [this, generation]() {
		if (!_scanning || generation != _scanGeneration) {
			return;
		}
		_activeSockets--;
		_totalTested++;

		if (_currentCandidateIndex < (int)_candidates.size()) {
			const auto next = _currentCandidateIndex++;
			testCandidate(_candidates[next]);
		} else if (_activeSockets == 0) {
			_scanning = false;
			FlushPendingAlive();
			gKnownProxyKeys.clear();
			if (_onLog) {
				_onLog(u"Сканирование завершено. Доступно: %1 из %2."_q
					.arg(_aliveFound)
					.arg(_totalTested));
			}
			if (_onDone) {
				_onDone(_aliveFound, _totalTested);
			}
		}
	};

	QObject::connect(socket, &QTcpSocket::connected, [=]() {
		if (!cleanup()) return;
		if (!_scanning || generation != _scanGeneration) {
			return;
		}
		const auto pingMs = int(elapsed->elapsed());

		// Add or update in proxy list
		auto aliveProxy = proxy;
		if (!aliveProxy.valid()
			|| !MTP::DcOptions::ValidateSecret(aliveProxy.secretFromMtprotoPassword())) {
			proceedNext();
			return;
		}
		aliveProxy.lastPingMs = pingMs;
		aliveProxy.lastCheck = base::unixtime::now();
		aliveProxy.source = 1;

		const auto key = NormalizeHost(aliveProxy.host) + u':' + QString::number(aliveProxy.port);
		if (gKnownProxyKeys.insert(key).second) {
			_aliveFound++;
			if (_onLog) {
				_onLog(u"MTProto %1:%2 — %3 мс"_q
					.arg(aliveProxy.host)
					.arg(aliveProxy.port)
					.arg(pingMs));
			}
		}
		gPendingAlive.push_back(std::move(aliveProxy));
		if (gPendingAlive.size() >= kAliveFlushBatchSize) {
			FlushPendingAlive();
		}

		proceedNext();
	});

	auto onFail = [=]() {
		if (!cleanup()) return;
		proceedNext();
	};

	QObject::connect(timer, &QTimer::timeout, onFail);
	QObject::connect(socket, &QTcpSocket::errorOccurred, onFail);

	timer->start(kCheckTimeoutMs);
	QHostAddress literal;
	if (literal.setAddress(proxy.host)) {
		if (IsDisallowedAddress(literal)) {
			onFail();
			return;
		}
		socket->connectToHost(literal, proxy.port);
		return;
	}
	const auto scope = gScanScope;
	*lookupId = QHostInfo::lookupHost(proxy.host, scope.data(), [=](const QHostInfo &info) {
		*lookupId = -1;
		if (*settled) {
			return;
		}
		const auto addresses = info.addresses();
		if (info.error() != QHostInfo::NoError || addresses.isEmpty()) {
			onFail();
			return;
		}
		for (const auto &addr : addresses) {
			if (IsDisallowedAddress(addr)) {
				onFail();
				return;
			}
		}
		socket->connectToHost(addresses.front(), proxy.port);
	});
}

} // namespace Novagram::Scanner
