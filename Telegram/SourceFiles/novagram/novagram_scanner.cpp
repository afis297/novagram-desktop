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
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QTcpSocket>

namespace Novagram::Scanner {
namespace {

constexpr auto kThreeDaysSeconds = 3 * 86400;
constexpr auto kMaxConcurrentChecks = 32;
constexpr auto kCheckTimeoutMs = 2000;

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
		// Clean up any corrupt/invalid proxies
		if (!it->valid()
			|| (it->type == MTP::ProxyData::Type::Mtproto
				&& !MTP::DcOptions::ValidateSecret(it->secretFromMtprotoPassword()))) {
			it = list.erase(it);
			continue;
		}

		// STRICT INVARIANT: User-created proxies (source == 0) MUST NEVER BE DELETED!
		if (it->source == 0) {
			++it;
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

int DeduplicateProxies() {
	auto list = Core::App().settings().proxy().list();
	if (list.empty()) {
		return 0;
	}
	const auto selected = Core::App().settings().proxy().selected();
	auto normalizeHost = [](QString host) {
		host = host.trimmed().toLower();
		while (host.endsWith('.')) {
			host.chop(1);
		}
		return host;
	};

	const auto selectedKey = selected
		? (normalizeHost(selected.host) + u':' + QString::number(selected.port))
		: QString();

	std::vector<MTP::ProxyData> deduped;
	deduped.reserve(list.size());
	std::map<QString, size_t> seen;
	int removedCount = 0;
	bool listModified = false;
	MTP::ProxyData newSelected = selected;

	for (auto p : list) {
		const auto normHost = normalizeHost(p.host);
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

		const auto key = normHost + u':' + QString::number(p.port);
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
	if (trimmed.isEmpty() || _sources.contains(trimmed)) {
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
	_candidates.clear();
	_currentCandidateIndex = 0;
	_activeSockets = 0;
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
	_candidates.clear();
	_currentCandidateIndex = 0;
	_activeSockets = 0;
	_aliveFound = 0;
	_totalTested = 0;

	if (_onLog) {
		_onLog(u"Запуск сканирования MTProto-прокси..."_q);
		_onLog(u"Запрос источников (%1)..."_q.arg(_sources.size()));
	}

	fetchNextSource();
}

void Engine::fetchNextSource() {
	if (!_scanning) return;

	auto nam = new QNetworkAccessManager();
	auto pendingCount = std::make_shared<int>(_sources.size());

	if (_sources.isEmpty()) {
		if (_onLog) _onLog(u"Нет доступных источников для сканирования."_q);
		stopScan();
		if (_onDone) _onDone(0, 0);
		nam->deleteLater();
		return;
	}

	for (const auto &srcUrl : _sources) {
		const auto req = QNetworkRequest(QUrl(srcUrl));
		auto reply = nam->get(req);
		QObject::connect(reply, &QNetworkReply::finished, [=]() {
			reply->deleteLater();
			if (reply->error() == QNetworkReply::NoError) {
				const auto content = QString::fromUtf8(reply->readAll());
				processSourceContent(content);
			} else {
				if (_onLog) {
					_onLog(u"Ошибка загрузки %1: %2"_q.arg(srcUrl, reply->errorString()));
				}
			}

			(*pendingCount)--;
			if (*pendingCount <= 0) {
				nam->deleteLater();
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
	auto normalizeHost = [](QString host) {
		host = host.trimmed();
		while (host.endsWith('.')) {
			host.chop(1);
		}
		return host;
	};

	// Parse tg://proxy?server=...&port=...&secret=...
	static const auto kRegexTg = QRegularExpression(
		u"(?:tg://proxy\\?|https://t.me/proxy\\?)([^\\s\"'<>]+)"_q);

	auto matchIt = kRegexTg.globalMatch(content);
	while (matchIt.hasNext()) {
		const auto match = matchIt.next();
		const auto queryStr = match.captured(1);
		const auto query = QUrlQuery(queryStr);
		const auto server = normalizeHost(query.queryItemValue(u"server"_q));
		const auto port = query.queryItemValue(u"port"_q).toUInt();
		const auto secret = (query.hasQueryItem(u"secret"_q)
			? query.queryItemValue(u"secret"_q)
			: query.queryItemValue(u"password"_q)).trimmed();

		if (!server.isEmpty() && port > 0) {
			MTP::ProxyData p;
			p.type = MTP::ProxyData::Type::Mtproto;
			p.host = server;
			p.port = port;
			p.password = secret;
			p.source = 1; // Scanner

			if (!p.valid() || !MTP::DcOptions::ValidateSecret(p.secretFromMtprotoPassword())) {
				continue;
			}

			const auto norm = server.toLower();
			bool exists = false;
			for (const auto &c : _candidates) {
				if (c.host.toLower() == norm && c.port == p.port) {
					exists = true;
					break;
				}
			}
			if (!exists) {
				_candidates.push_back(p);
			}
		}
	}

	// Also parse host:port:secret format
	static const auto kRegexDirect = QRegularExpression(
		u"([a-zA-Z0-9.-]+):(\\d{2,5}):([a-zA-Z0-9_-]{22,})"_q);
	auto dirIt = kRegexDirect.globalMatch(content);
	while (dirIt.hasNext()) {
		const auto match = dirIt.next();
		const auto server = normalizeHost(match.captured(1));
		const auto port = match.captured(2).toUInt();
		const auto secret = match.captured(3).trimmed();

		if (!server.isEmpty() && port > 0) {
			MTP::ProxyData p;
			p.type = MTP::ProxyData::Type::Mtproto;
			p.host = server;
			p.port = port;
			p.password = secret;
			p.source = 1; // Scanner

			if (!p.valid() || !MTP::DcOptions::ValidateSecret(p.secretFromMtprotoPassword())) {
				continue;
			}

			const auto norm = server.toLower();
			bool exists = false;
			for (const auto &c : _candidates) {
				if (c.host.toLower() == norm && c.port == p.port) {
					exists = true;
					break;
				}
			}
			if (!exists) {
				_candidates.push_back(p);
			}
		}
	}
}

void Engine::testCandidate(const MTP::ProxyData &proxy) {
	if (!_scanning) return;

	_activeSockets++;
	auto socket = new QTcpSocket();
	auto timer = new QTimer();
	timer->setSingleShot(true);

	auto elapsed = std::make_shared<QElapsedTimer>();
	elapsed->start();

	auto cleanup = [=]() {
		timer->stop();
		timer->deleteLater();
		socket->abort();
		socket->deleteLater();
	};

	auto proceedNext = [this]() {
		if (!_scanning) {
			return;
		}
		_activeSockets--;
		_totalTested++;

		if (_currentCandidateIndex < (int)_candidates.size()) {
			const auto next = _currentCandidateIndex++;
			testCandidate(_candidates[next]);
		} else if (_activeSockets == 0) {
			_scanning = false;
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
		const auto pingMs = int(elapsed->elapsed());
		cleanup();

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

		auto list = Core::App().settings().proxy().list();
		bool found = false;
		const auto normAlive = aliveProxy.host.trimmed().toLower();
		for (auto &existing : list) {
			auto normExisting = existing.host.trimmed().toLower();
			while (normExisting.endsWith('.')) {
				normExisting.chop(1);
			}
			if (normExisting == normAlive && existing.port == aliveProxy.port) {
				existing.lastPingMs = pingMs;
				existing.lastCheck = aliveProxy.lastCheck;
				found = true;
				break;
			}
		}
		if (!found) {
			list.push_back(aliveProxy);
			_aliveFound++;
			if (_onLog) {
				_onLog(u"MTProto %1:%2 — %3 мс"_q
					.arg(aliveProxy.host)
					.arg(aliveProxy.port)
					.arg(pingMs));
			}
		}
		Core::App().settings().proxy().setList(std::move(list));

		proceedNext();
	});

	auto onFail = [=]() {
		cleanup();
		proceedNext();
	};

	QObject::connect(timer, &QTimer::timeout, onFail);
	QObject::connect(socket, &QTcpSocket::errorOccurred, onFail);

	timer->start(kCheckTimeoutMs);
	socket->connectToHost(proxy.host, proxy.port);
}

} // namespace Novagram::Scanner
