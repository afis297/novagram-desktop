/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_tags.h"
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"
#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_privacy.h"
#include "novagram/novagram_theme.h"
#include "novagram/novagram_voice_filter.h"
#include "window/themes/window_theme.h"

#include "apiwrap.h"
#include "base/random.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_message_reaction_id.h"
#include "data/data_message_reactions.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "main/main_session.h"
#include <QtCore/QSet>
#include <QtCore/QMutex>
#include <QtCore/QDateTime>
#include <QtCore/QTimer>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QCryptographicHash>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QNetworkInterface>

#include <openssl/evp.h>
#include <openssl/sha.h>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include <memory>

namespace Novagram::Tags {
namespace {

QMap<QString, QStringList> gTagsCache;
QMap<QString, QStringList> gReactionTagsCache;
bool gTagsCacheLoaded = false;

QString TagsFilePath() {
	return DataFilePath(u"novagram_local_tags.json"_q);
}

QMap<QString, QStringList> ReadTagMapObject(const QJsonObject &obj) {
	QMap<QString, QStringList> result;
	for (auto it = obj.begin(); it != obj.end(); ++it) {
		QStringList list;
		if (it.value().isArray()) {
			for (const auto &val : it.value().toArray()) {
				const auto s = val.toString().trimmed();
				if (!s.isEmpty() && !list.contains(s)) {
					list.append(s);
				}
			}
		}
		if (!list.isEmpty()) {
			result.insert(it.key(), list);
		}
	}
	return result;
}

QJsonObject WriteTagMapObject(const QMap<QString, QStringList> &map) {
	QJsonObject obj;
	for (auto it = map.begin(); it != map.end(); ++it) {
		QJsonArray arr;
		for (const auto &tag : it.value()) {
			arr.append(tag);
		}
		obj.insert(it.key(), arr);
	}
	return obj;
}

int MergeTagMap(
		QMap<QString, QStringList> &dst,
		const QMap<QString, QStringList> &src) {
	int added = 0;
	for (auto it = src.begin(); it != src.end(); ++it) {
		auto list = dst.value(it.key());
		auto modified = false;
		for (const auto &tag : it.value()) {
			const auto trimmed = tag.trimmed();
			if (!trimmed.isEmpty() && !list.contains(trimmed)) {
				list.append(trimmed);
				modified = true;
			}
		}
		if (!list.isEmpty()) {
			dst.insert(it.key(), list);
			if (modified) {
				++added;
			}
		}
	}
	return added;
}

void EnsureTagsLoaded() {
	if (gTagsCacheLoaded) {
		return;
	}
	QMap<QString, QStringList> tagsResult;
	QMap<QString, QStringList> reactionTagsResult;
	auto file = QFile(TagsFilePath());
	if (file.open(QIODevice::ReadOnly)) {
		const auto doc = QJsonDocument::fromJson(file.readAll());
		if (doc.isObject()) {
			const auto root = doc.object();
			tagsResult = ReadTagMapObject(root.value(u"tags"_q).toObject());
			reactionTagsResult = ReadTagMapObject(
				root.value(u"reaction_tags"_q).toObject());
		}
	}
	gTagsCache = std::move(tagsResult);
	gReactionTagsCache = std::move(reactionTagsResult);
	gTagsCacheLoaded = true;
}

const QMap<QString, QStringList> &LoadTags() {
	EnsureTagsLoaded();
	return gTagsCache;
}

void SaveTagsFile() {
	EnsureTagsLoaded();
	const auto path = TagsFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		QJsonObject root;
		root.insert(u"tags"_q, WriteTagMapObject(gTagsCache));
		root.insert(u"reaction_tags"_q, WriteTagMapObject(gReactionTagsCache));
		file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
		file.commit();
	}
}

void SaveTags(const QMap<QString, QStringList> &map) {
	EnsureTagsLoaded();
	gTagsCache = map;
	SaveTagsFile();
}

constexpr quint16 kDefaultSyncPort = 24545;

[[nodiscard]] QString NormalizePeerHostPort(const QString &raw) {
	const auto t = raw.trimmed();
	if (t.isEmpty()) {
		return {};
	}
	if (t.startsWith('[')) {
		const auto parsed = QUrl(u"http://"_q + t);
		if (parsed.isValid() && !parsed.host().isEmpty()) {
			const auto port = (parsed.port() > 0) ? parsed.port() : kDefaultSyncPort;
			return u"[%1]:%2"_q.arg(parsed.host()).arg(port);
		}
		return t;
	}
	const auto colon = t.lastIndexOf(':');
	if (colon > 0 && t.indexOf(':') == colon) {
		bool ok = false;
		const auto port = t.mid(colon + 1).toInt(&ok);
		if (ok && port > 0 && port <= 65535) {
			return u"%1:%2"_q.arg(t.left(colon)).arg(port);
		}
	}
	return t.contains(':')
		? u"[%1]:%2"_q.arg(t).arg(kDefaultSyncPort)
		: u"%1:%2"_q.arg(t).arg(kDefaultSyncPort);
}

[[nodiscard]] quint64 CurrentSyncUserId() {
	if (const auto session = Core::App().maybePrimarySession()) {
		return session->userId().bare;
	}
	return 0;
}

[[nodiscard]] qint64 CurrentSyncAccountId() {
	return qint64(CurrentSyncUserId() & PeerId::kChatTypeMask);
}

void WriteSecretFile(const QString &path, const QByteArray &data) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto out = QSaveFile(path);
	if (out.open(QIODevice::WriteOnly)) {
#ifdef Q_OS_UNIX
		::fchmod(out.handle(), 0600);
#endif
		out.write(data);
		if (out.commit()) {
			QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
		}
	}
}

} // namespace

void SetMessageTags(MsgId msgId, const QStringList &tags) {
	auto map = LoadTags();
	const auto key = QString::number(msgId.bare);
	QStringList clean;
	for (const auto &t : tags) {
		const auto trimmed = t.trimmed();
		if (!trimmed.isEmpty() && !clean.contains(trimmed)) {
			clean.append(trimmed);
		}
	}
	if (clean.isEmpty()) {
		map.remove(key);
	} else {
		map.insert(key, clean);
	}
	SaveTags(map);
}

QStringList GetMessageTags(MsgId msgId) {
	const auto &map = LoadTags();
	if (map.isEmpty()) {
		return {};
	}
	return map.value(QString::number(msgId.bare));
}

bool HasAnyTags(MsgId msgId) {
	const auto &map = LoadTags();
	if (map.isEmpty()) {
		return false;
	}
	return map.contains(QString::number(msgId.bare));
}

std::vector<TagInfo> GetAllTags() {
	const auto &map = LoadTags();
	QMap<QString, int> counts;
	for (const auto &list : map) {
		for (const auto &tag : list) {
			counts[tag]++;
		}
	}
	std::vector<TagInfo> result;
	result.reserve(counts.size());
	for (auto it = counts.begin(); it != counts.end(); ++it) {
		result.push_back({ it.key(), it.value() });
	}
	return result;
}

std::vector<MsgId> GetMessagesByTag(const QString &tag) {
	auto clean = tag.trimmed();
	if (clean.startsWith('#')) {
		clean = clean.mid(1).trimmed();
	}
	const auto &map = LoadTags();
	std::vector<MsgId> result;
	for (auto it = map.begin(); it != map.end(); ++it) {
		bool match = false;
		if (clean.isEmpty()) {
			match = !it.value().isEmpty();
		} else {
			for (const auto &t : it.value()) {
				auto cleanT = t.trimmed();
				if (cleanT.startsWith('#')) {
					cleanT = cleanT.mid(1).trimmed();
				}
				if (cleanT.compare(clean, Qt::CaseInsensitive) == 0
					|| cleanT.contains(clean, Qt::CaseInsensitive)
					|| clean.contains(cleanT, Qt::CaseInsensitive)) {
					match = true;
					break;
				}
			}
		}
		if (match) {
			result.push_back(MsgId(it.key().toLongLong()));
		}
	}
	return result;
}

void SetReactionTag(MsgId msgId, const QString &tagKey, bool added) {
	const auto trimmed = tagKey.trimmed();
	if (trimmed.isEmpty() || !msgId) {
		return;
	}
	EnsureTagsLoaded();
	const auto key = QString::number(msgId.bare);
	auto list = gReactionTagsCache.value(key);
	if (added) {
		if (list.contains(trimmed)) {
			return;
		}
		list.append(trimmed);
		gReactionTagsCache.insert(key, list);
	} else {
		if (!list.removeAll(trimmed)) {
			return;
		}
		if (list.isEmpty()) {
			gReactionTagsCache.remove(key);
		} else {
			gReactionTagsCache.insert(key, list);
		}
	}
	SaveTagsFile();
}

QStringList GetReactionTagsForMessage(MsgId msgId) {
	if (!msgId) {
		return {};
	}
	EnsureTagsLoaded();
	return gReactionTagsCache.value(QString::number(msgId.bare));
}

QMap<QString, int> GetAllReactionTagCounts() {
	EnsureTagsLoaded();
	QMap<QString, int> counts;
	for (auto it = gReactionTagsCache.begin(); it != gReactionTagsCache.end(); ++it) {
		for (const auto &k : it.value()) {
			counts[k]++;
		}
	}
	return counts;
}

std::vector<MsgId> GetMessagesByReactionTags(const QStringList &tagKeys) {
	EnsureTagsLoaded();
	std::vector<MsgId> result;
	if (tagKeys.isEmpty() || gReactionTagsCache.isEmpty()) {
		return result;
	}
	for (auto it = gReactionTagsCache.begin(); it != gReactionTagsCache.end(); ++it) {
		const auto match = ranges::any_of(tagKeys, [&](const QString &k) {
			return it.value().contains(k, Qt::CaseInsensitive);
		});
		if (match) {
			if (const auto id = it.key().toLongLong(); id > 0) {
				result.push_back(MsgId(id));
			}
		}
	}
	ranges::sort(result, ranges::greater(), [](MsgId id) { return id.bare; });
	return result;
}

std::vector<not_null<HistoryItem*>> CollectLocalReactionTagMatches(
		History *history,
		PeerData *savedPeer,
		const std::vector<Data::ReactionId> &tags,
		const QString &query,
		std::vector<MsgId> *missingIds) {
	std::vector<not_null<HistoryItem*>> out;
	if (!history || tags.empty()) {
		return out;
	}
	base::flat_set<not_null<HistoryItem*>> seen;
	const auto matchesFilters = [&](not_null<HistoryItem*> item) {
		if (savedPeer) {
			const auto sublist = item->savedSublist();
			if (!sublist || sublist->sublistPeer().get() != savedPeer) {
				return false;
			}
		}
		return query.isEmpty()
			|| item->originalText().text.contains(query, Qt::CaseInsensitive);
	};
	for (auto b = history->blocks.rbegin(); b != history->blocks.rend(); ++b) {
		const auto &list = (*b)->messages;
		for (auto m = list.rbegin(); m != list.rend(); ++m) {
			const auto item = (*m)->data();
			const auto chosen = item->chosenReactions();
			const auto hasTag = ranges::any_of(tags, [&](const Data::ReactionId &tag) {
				return ranges::contains(chosen, tag);
			});
			if (hasTag && matchesFilters(item) && seen.emplace(item).second) {
				out.push_back(item);
			}
		}
	}
	QStringList tagKeys;
	tagKeys.reserve(tags.size());
	for (const auto &tag : tags) {
		tagKeys.append(Data::ReactionEntityData(tag));
	}
	for (const auto &msgId : GetMessagesByReactionTags(tagKeys)) {
		if (const auto item = history->owner().message(history->peer->id, msgId)) {
			if (matchesFilters(item) && seen.emplace(item).second) {
				out.push_back(item);
			}
		} else if (missingIds) {
			missingIds->push_back(msgId);
		}
	}
	ranges::sort(out, ranges::greater(), [](not_null<HistoryItem*> item) {
		return item->id.bare;
	});
	return out;
}

QMap<QString, QStringList> ExportAllTagsMap() {
	return LoadTags();
}

void ImportAndMergeTagsMap(const QMap<QString, QStringList> &incoming) {
	auto current = LoadTags();
	MergeTagMap(current, incoming);
	SaveTags(current);
}

SyncServer &SyncServer::Instance() {
	static SyncServer instance;
	return instance;
}

SyncServer::SyncServer() {
	auto logFile = QFile(DataFilePath(u"novagram_sync_log.txt"_q));
	if (logFile.open(QIODevice::ReadOnly)) {
		const auto text = QString::fromUtf8(logFile.readAll());
		_logs = text.split('\n', Qt::SkipEmptyParts);
		if (_logs.size() > 100) {
			_logs = _logs.mid(_logs.size() - 100);
		}
	}
	auto peerFile = QFile(DataFilePath(u"novagram_sync_peer"_q));
	if (peerFile.open(QIODevice::ReadOnly)) {
		_lastPeer = NormalizePeerHostPort(QString::fromUtf8(peerFile.readAll()));
	}
	auto peerSecFile = QFile(DataFilePath(u"novagram_sync_peer_secret"_q));
	if (peerSecFile.open(QIODevice::ReadOnly)) {
		_lastPeerSecret = QString::fromUtf8(peerSecFile.readAll()).trimmed();
	}
	const auto secretPath = DataFilePath(u"novagram_sync_secret"_q);
	auto file = QFile(secretPath);
	if (file.open(QIODevice::ReadOnly)) {
		const auto saved = QString::fromUtf8(file.readAll()).trimmed();
		if (saved.size() >= 16) {
			_secret = saved;
			return;
		}
	}
	auto raw = QByteArray(16, Qt::Uninitialized);
	base::RandomFill(raw.data(), raw.size());
	_secret = QString::fromLatin1(raw.toHex());
	WriteSecretFile(secretPath, _secret.toUtf8());
}

SyncServer::~SyncServer() {
	stop();
}

bool SyncServer::start(quint16 port) {
	if (_server && _server->isListening()) {
		return true;
	}
	if (!_server) {
		_server = new QTcpServer(this);
		connect(_server, &QTcpServer::newConnection, this, &SyncServer::onNewConnection);
	}
	_port = port;
	auto ok = _server->listen(QHostAddress::AnyIPv4, _port);
	if (!ok && _server->serverError() == QAbstractSocket::AddressInUseError) {
		constexpr auto kPortAttempts = 16;
		for (auto i = 1; i < kPortAttempts && !ok; ++i) {
			if (port + i > 65535) {
				break;
			}
			_port = quint16(port + i);
			ok = _server->listen(QHostAddress::AnyIPv4, _port);
		}
	}
	if (!ok) {
		_port = 0;
	}
	addLog(ok
		? u"Сервер запущен на %1:%2"_q.arg(localAddress()).arg(_port)
		: u"Ошибка запуска сервера на порту %1: %2"_q.arg(port).arg(_server->errorString()));
	if (ok && !_syncTimer) {
		_lastAutoSyncMs = QDateTime::currentMSecsSinceEpoch();
		_syncTimer = new QTimer(this);
		connect(_syncTimer, &QTimer::timeout, this, [=] {
			const auto mins = OptionSyncIntervalMinutes.value();
			if (mins <= 0 || _lastPeer.isEmpty()) {
				return;
			}
			const auto nowMs = QDateTime::currentMSecsSinceEpoch();
			if (nowMs - _lastAutoSyncMs >= qint64(mins) * 60'000LL) {
				_lastAutoSyncMs = nowMs;
				syncWithPeer(_lastPeer, QString(), nullptr);
			}
		});
		_syncTimer->start(60'000);
	}
	return ok;
}

void SyncServer::stop() {
	if (_server && _server->isListening()) {
		_server->close();
		addLog(u"Сервер остановлен"_q);
	}
}

bool SyncServer::isRunning() const {
	return _server && _server->isListening();
}

quint16 SyncServer::port() const {
	return _port;
}

QString SyncServer::localAddress() const {
	const auto interfaces = QNetworkInterface::allInterfaces();
	for (const auto &iface : interfaces) {
		if (iface.flags().testFlag(QNetworkInterface::IsUp)
			&& !iface.flags().testFlag(QNetworkInterface::IsLoopBack)) {
			const auto entries = iface.addressEntries();
			for (const auto &entry : entries) {
				const auto ip = entry.ip();
				if (ip.protocol() == QAbstractSocket::IPv4Protocol) {
					return ip.toString();
				}
			}
		}
	}
	return u"127.0.0.1"_q;
}

QString SyncServer::secret() const {
	return _secret;
}

QString SyncServer::pairingQrString() const {
	if (!isRunning()) {
		return {};
	}
	return u"owpg://synctags?ip=%1&port=%2&secret=%3"_q
		.arg(localAddress())
		.arg(_port)
		.arg(_secret);
}

QString SyncServer::logsText() const {
	return _logs.join('\n');
}

QString SyncServer::lastPeer() const {
	return _lastPeer;
}

void SyncServer::refreshLocalState() {
	Deleted::Apply(Core::App().maybePrimarySession());
	Core::App().saveSettingsDelayed();
	addLog(u"Локальное состояние обновлено (сервер %1:%2 ждёт телефон)"_q
		.arg(localAddress())
		.arg(_port));
	_syncedEvents.fire(0);
}

void SyncServer::clearLogs() {
	_logs.clear();
	QFile::remove(DataFilePath(u"novagram_sync_log.txt"_q));
	_logsChanged.fire({});
}

void SyncServer::addLog(const QString &entry) {
	const auto line = u"[%1] %2"_q
		.arg(QDateTime::currentDateTime().toString(u"dd.MM HH:mm:ss"_q))
		.arg(entry);
	_logs.append(line);
	if (_logs.size() > 100) {
		_logs.removeFirst();
	}
	auto out = QSaveFile(DataFilePath(u"novagram_sync_log.txt"_q));
	if (out.open(QIODevice::WriteOnly)) {
		out.write(_logs.join('\n').toUtf8());
		out.commit();
	}
	_logsChanged.fire({});
}

namespace {

constexpr auto kMaxSyncBodyBytes = 4 * 1024 * 1024;
// Leave headroom for AES-GCM + base64 (~34% expansion) inside kMaxSyncBodyBytes.
constexpr auto kMaxPlainSyncBytes = 2800 * 1024;
qint64 gDesktopSettingsTs = 0;
qint64 gDesktopAppearanceTs = 0;
bool gDesktopSettingsTsLoaded = false;

void EnsureDesktopSettingsTsLoaded() {
	if (gDesktopSettingsTsLoaded) {
		return;
	}
	gDesktopSettingsTsLoaded = true;
	QFile f(DataFilePath(u"novagram_settings_ts"_q));
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto raw = f.readAll().trimmed();
	bool ok = false;
	const auto legacyTs = raw.toLongLong(&ok);
	if (ok) {
		gDesktopSettingsTs = legacyTs;
		gDesktopAppearanceTs = legacyTs;
		return;
	}
	const auto doc = QJsonDocument::fromJson(raw);
	if (doc.isObject()) {
		const auto obj = doc.object();
		gDesktopSettingsTs = obj.value(u"settings"_q).toInteger();
		gDesktopAppearanceTs = obj.value(u"appearance"_q).toInteger();
	}
}

void SaveDesktopSyncTs() {
	gDesktopSettingsTsLoaded = true;
	QJsonObject obj;
	obj.insert(u"settings"_q, gDesktopSettingsTs);
	obj.insert(u"appearance"_q, gDesktopAppearanceTs);
	QSaveFile out(DataFilePath(u"novagram_settings_ts"_q));
	if (out.open(QIODevice::WriteOnly)) {
		out.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		out.commit();
	}
}

void SaveDesktopSettingsTs(qint64 ts) {
	EnsureDesktopSettingsTsLoaded();
	gDesktopSettingsTs = ts;
	SaveDesktopSyncTs();
}

void SaveDesktopAppearanceTs(qint64 ts) {
	EnsureDesktopSettingsTsLoaded();
	gDesktopAppearanceTs = ts;
	SaveDesktopSyncTs();
}

bool FilterAndTrimKeepArrays(QJsonObject &root, qint64 sinceTs) {
	if (sinceTs > 0) {
		const auto filterByTs = [&](const QString &key, auto &&tsOf) {
			if (!root.contains(key)) {
				return;
			}
			QJsonArray filtered;
			for (const auto &v : root.value(key).toArray()) {
				if (tsOf(v.toObject()) >= sinceTs) {
					filtered.append(v);
				}
			}
			root.insert(key, filtered);
		};
		filterByTs(u"deleted"_q, [](const QJsonObject &o) {
			return KeepDetail::JsonInt64(o.value(u"t"_q));
		});
		filterByTs(u"localDeleted"_q, [](const QJsonObject &o) {
			return KeepDetail::JsonInt64(o.value(u"t"_q));
		});
		if (root.contains(u"editHistory"_q)) {
			QJsonArray filteredGroups;
			for (const auto &gv : root.value(u"editHistory"_q).toArray()) {
				auto group = gv.toObject();
				QJsonArray keptEntries;
				for (const auto &ev : group.value(u"entries"_q).toArray()) {
					const auto entry = ev.toObject();
					const auto ts = std::max(
						KeepDetail::JsonInt64(entry.value(u"date"_q)),
						KeepDetail::JsonInt64(entry.value(u"cr"_q)));
					if (ts >= sinceTs) {
						keptEntries.append(entry);
					}
				}
				if (!keptEntries.isEmpty()) {
					group.insert(u"entries"_q, keptEntries);
					filteredGroups.append(group);
				}
			}
			root.insert(u"editHistory"_q, filteredGroups);
		}
	}
	bool truncated = false;
	const auto payloadSize = [&] {
		return QJsonDocument(root).toJson(QJsonDocument::Compact).size();
	};
	while (payloadSize() > kMaxPlainSyncBytes) {
		truncated = true;
		auto edits = root.value(u"editHistory"_q).toArray();
		if (!edits.isEmpty()) {
			const auto drop = std::max<qsizetype>(1, edits.size() / 4);
			for (qsizetype i = 0; i < drop && !edits.isEmpty(); ++i) {
				edits.removeFirst();
			}
			root.insert(u"editHistory"_q, edits);
			continue;
		}
		auto deleted = root.value(u"deleted"_q).toArray();
		if (!deleted.isEmpty()) {
			const auto drop = std::max<qsizetype>(1, deleted.size() / 4);
			for (qsizetype i = 0; i < drop && !deleted.isEmpty(); ++i) {
				deleted.removeFirst();
			}
			root.insert(u"deleted"_q, deleted);
			continue;
		}
		auto localDeleted = root.value(u"localDeleted"_q).toArray();
		if (!localDeleted.isEmpty()) {
			const auto drop = std::max<qsizetype>(1, localDeleted.size() / 4);
			for (qsizetype i = 0; i < drop && !localDeleted.isEmpty(); ++i) {
				localDeleted.removeFirst();
			}
			root.insert(u"localDeleted"_q, localDeleted);
			continue;
		}
		break;
	}
	if (truncated) {
		root.insert(u"truncated"_q, true);
	}
	return truncated;
}

} // namespace

QJsonObject ExportSettingsJson() {
	QJsonObject s;
	s.insert(u"saveDeletedMessages"_q, OptionSaveDeletedMessages.value());
	s.insert(u"saveEditedMessages"_q, OptionSaveEditedMessages.value());
	s.insert(u"saveDeletedUsers"_q, OptionSaveDeletedUsers.value());
	s.insert(u"saveDeletedGroups"_q, OptionSaveDeletedGroups.value());
	s.insert(u"saveDeletedChannels"_q, OptionSaveDeletedChannels.value());
	s.insert(u"saveEditedUsers"_q, OptionSaveEditedUsers.value());
	s.insert(u"saveEditedGroups"_q, OptionSaveEditedGroups.value());
	s.insert(u"saveEditedChannels"_q, OptionSaveEditedChannels.value());
	s.insert(u"adblockEnabled"_q, AdBlock::IsEnabled());
	s.insert(u"screenshotMode"_q, Privacy::IsScreenshotMode());
	s.insert(u"localPremium"_q, OptionLocalPremium.value());
	{
		const auto localStatus = KeepDetail::ParseLocalEmojiStatus(
			OptionLocalEmojiStatus.value(),
			CurrentSyncUserId());
		s.insert(
			u"localEmojiStatus"_q,
			(localStatus && *localStatus > 0)
				? QString::number(*localStatus)
				: QString());
	}
	s.insert(u"showPollVotes"_q, OptionShowPollVotes.value());
	s.insert(u"showForwardsCount"_q, OptionShowForwardsCount.value());
	s.insert(u"hidePremium"_q, OptionHidePremium.value());
	s.insert(u"hidePremiumStar"_q, OptionHidePremiumStar.value());
	s.insert(u"disableVideoAvatars"_q, OptionDisableVideoAvatars.value());
	s.insert(u"disableChannelWallpapers"_q, OptionDisableChannelWallpapers.value());
	s.insert(u"allowCopyProtected"_q, OptionAllowCopyProtected.value());
	s.insert(u"confirmCalls"_q, OptionConfirmCalls.value());
	s.insert(u"deletedGhostIcon"_q, OptionDeletedGhostIcon.value());
	s.insert(u"unlimitedLocalFolders"_q, OptionUnlimitedLocalFolders.value());
	s.insert(u"ghostReadMessages"_q, OptionGhostReadMessages.value());
	s.insert(u"ghostReadStories"_q, OptionGhostReadStories.value());
	s.insert(u"ghostTyping"_q, OptionGhostTyping.value());
	s.insert(u"ghostOnline"_q, OptionGhostOnline.value());
	s.insert(u"ghostReadOnReply"_q, OptionGhostReadOnReply.value());
	s.insert(u"ghostUsers"_q, OptionGhostUsers.value());
	s.insert(u"ghostGroups"_q, OptionGhostGroups.value());
	s.insert(u"ghostChannels"_q, OptionGhostChannels.value());
	s.insert(u"hideShareButton"_q, OptionHideShareButton.value());
	s.insert(u"hideStickerTime"_q, OptionHideStickerTime.value());
	s.insert(u"hideReactions"_q, OptionHideReactions.value());
	s.insert(u"showForwardDate"_q, OptionShowForwardDate.value());
	s.insert(u"openLinksWithoutConfirm"_q, OptionOpenLinksWithoutConfirm.value());
	s.insert(u"stripBotLinkParams"_q, OptionStripBotLinkParams.value());
	s.insert(u"anonymizeFilenames"_q, OptionAnonymizeFilenames.value());
	s.insert(u"sendLinksWithoutPreview"_q, OptionSendLinksWithoutPreview.value());
	s.insert(u"quickRepeat"_q, OptionQuickRepeat.value());
	s.insert(u"goToFirstMessage"_q, OptionGoToFirstMessage.value());
	s.insert(u"skipOwnVoiceOnAutoplay"_q, OptionSkipOwnVoiceAutoplay.value());
	s.insert(u"showIdAndDcInProfile"_q, OptionShowIdAndDcInProfile.value());
	s.insert(u"showSecondsInMessages"_q, OptionShowSecondsInMessages.value());
	s.insert(u"showVoiceFileSize"_q, OptionShowVoiceFileSize.value());
	s.insert(u"addCommaAfterMention"_q, OptionAddCommaAfterMention.value());
	s.insert(u"revealSpoilersImmediately"_q, OptionRevealSpoilersImmediately.value());
	s.insert(u"hideSendAsButton"_q, OptionHideSendAsButton.value());
	s.insert(u"hideSendGiftButton"_q, OptionHideSendGiftButton.value());
	s.insert(u"disableGreetingSticker"_q, OptionDisableGreetingSticker.value());
	s.insert(u"hideSimilarChannels"_q, OptionHideSimilarChannels.value());
	s.insert(u"disableNumberRounding"_q, OptionDisableNumberRounding.value());
	s.insert(u"stripExifOnSend"_q, OptionStripExifOnSend.value());
	s.insert(u"disableQuickReaction"_q, OptionDisableQuickReaction.value());
	s.insert(u"hidePhoneNumber"_q, OptionHidePhoneNumber.value());
	s.insert(u"shareWithoutSound"_q, OptionShareWithoutSound.value());
	s.insert(u"bubbleRadius"_q, OptionBubbleRadius.value());
	s.insert(u"avatarCorners"_q, OptionAvatarRadius.value());
	s.insert(u"recentOnlineDots"_q, OptionRecentOnlineDots.value());
	s.insert(u"trackLastSeenLocally"_q, OptionTrackLastSeenLocally.value());
	s.insert(u"disableCloudDrafts"_q, OptionDisableCloudDrafts.value());
	s.insert(u"disableGlobalSearch"_q, OptionDisableGlobalSearch.value());
	s.insert(u"openAsJson"_q, OptionOpenAsJson.value());
	s.insert(u"localTranslate"_q, OptionLocalTranslate.value());
	s.insert(u"hideOnlineCounter"_q, OptionHideOnlineCounter.value());
	s.insert(u"hideBlockedMessages"_q, OptionHideBlockedMessages.value());
	s.insert(u"hideSavedTags"_q, OptionHideSavedTags.value());
	s.insert(u"showOwnAvatarInGroups"_q, OptionShowOwnAvatarInGroups.value());
	s.insert(u"panguOnSend"_q, OptionPanguOnSend.value());
	s.insert(u"panguOnReceive"_q, OptionPanguOnReceive.value());
	s.insert(u"blockBotWebApps"_q, OptionBlockBotWebApps.value());
	s.insert(u"blockBotHtmlWidgets"_q, OptionBlockBotHtmlWidgets.value());
	s.insert(u"autoArchiveNonContacts"_q, OptionAutoArchiveNonContacts.value());
	s.insert(u"hideAiButton"_q, base::options::lookup<bool>("hide-ai-button").value());
	s.insert(u"disableStories"_q, OptionDisableStories.value());
	s.insert(u"classicUi"_q, OptionClassicUi.value());
	s.insert(u"disableAnimations"_q, OptionDisableAnimations.value());
	s.insert(u"bottomFolderTabs"_q, OptionBottomFolderTabs.value());
	s.insert(u"cfProxyEnabled"_q, OptionCfProxyEnabled.value());
	s.insert(u"cfProxyHttp2"_q, OptionCfProxyHttp2.value());
	s.insert(u"cfProxyCustomDomain"_q, OptionCfProxyCustomDomain.value());
	s.insert(u"cfProxyDomain"_q, OptionCfProxyDomain.value());
	s.insert(u"cfWorkerEnabled"_q, OptionCfWorkerEnabled.value());
	s.insert(u"cfWorkerDomains"_q, OptionCfWorkerDomains.value());
	s.insert(u"tgWsProxyEnabled"_q, OptionTgWsProxyEnabled.value());
	s.insert(u"tgWsProxyPort"_q, OptionTgWsProxyPort.value());
	s.insert(u"tgWsDcMap"_q, OptionTgWsDcMap.value());
	s.insert(u"emergencyProxy"_q, OptionEmergencyProxy.value());
	s.insert(u"hideAllChatsTab"_q, OptionHideAllChatsTab.value());
	s.insert(u"sendWithoutFormatting"_q, OptionSendWithoutFormatting.value());
	s.insert(u"nextUnreadShortcut"_q, OptionNextUnreadShortcut.value());
	s.insert(u"boostNetworkSpeed"_q, OptionBoostNetworkSpeed.value());
	s.insert(u"voiceFilterMode"_q, OptionVoiceFilterMode.value());
	s.insert(u"voiceTranscribeMode"_q, OptionVoiceTranscribeMode.value());
	s.insert(u"sttModel"_q, OptionSttModel.value());
	s.insert(u"translateProvider"_q, OptionTranslateProvider.value());
	s.insert(u"translateTargetLang"_q, OptionTranslateTargetLang.value());
	s.insert(u"translateModel"_q, OptionTranslateModel.value());
	s.insert(u"translatePrompt"_q, OptionTranslatePrompt.value());
	s.insert(u"activeTheme"_q, Novagram::CurrentSyncThemeName());
	return s;
}

void TouchSettingsTimestamp() {
	const auto now = QDateTime::currentMSecsSinceEpoch();
	EnsureDesktopSettingsTsLoaded();
	gDesktopSettingsTs = now;
	gDesktopAppearanceTs = now;
	SaveDesktopSyncTs();
}

void ApplySettingsJson(const QJsonObject &s) {
	const auto applyToggle = [&](const QString &key, base::options::toggle &opt) {
		if (s.contains(key)) {
			opt.set(s.value(key).toBool());
		}
	};
	applyToggle(u"saveDeletedMessages"_q, OptionSaveDeletedMessages);
	applyToggle(u"saveEditedMessages"_q, OptionSaveEditedMessages);
	applyToggle(u"saveDeletedUsers"_q, OptionSaveDeletedUsers);
	applyToggle(u"saveDeletedGroups"_q, OptionSaveDeletedGroups);
	applyToggle(u"saveDeletedChannels"_q, OptionSaveDeletedChannels);
	applyToggle(u"saveEditedUsers"_q, OptionSaveEditedUsers);
	applyToggle(u"saveEditedGroups"_q, OptionSaveEditedGroups);
	applyToggle(u"saveEditedChannels"_q, OptionSaveEditedChannels);
	applyToggle(u"localPremium"_q, OptionLocalPremium);
	if (s.contains(u"localEmojiStatus"_q)) {
		const auto incoming = s.value(u"localEmojiStatus"_q).toString().trimmed();
		const auto userId = CurrentSyncUserId();
		bool valid = incoming.isEmpty();
		quint64 docId = 0;
		if (!valid && KeepDetail::IsDigitsOnly(incoming)) {
			docId = incoming.toULongLong(&valid);
		}
		if (valid && userId != 0) {
			OptionLocalEmojiStatus.set(
				KeepDetail::UpdateLocalEmojiStatus(
					OptionLocalEmojiStatus.value(),
					userId,
					docId));
			if (const auto session = Core::App().maybePrimarySession()) {
				session->changes().peerUpdated(
					session->user(),
					Data::PeerUpdate::Flag::EmojiStatus);
			}
		}
	}
	applyToggle(u"showPollVotes"_q, OptionShowPollVotes);
	applyToggle(u"showForwardsCount"_q, OptionShowForwardsCount);
	applyToggle(u"hidePremium"_q, OptionHidePremium);
	applyToggle(u"hidePremiumStar"_q, OptionHidePremiumStar);
	applyToggle(u"disableVideoAvatars"_q, OptionDisableVideoAvatars);
	applyToggle(u"disableChannelWallpapers"_q, OptionDisableChannelWallpapers);
	applyToggle(u"allowCopyProtected"_q, OptionAllowCopyProtected);
	applyToggle(u"confirmCalls"_q, OptionConfirmCalls);
	applyToggle(u"deletedGhostIcon"_q, OptionDeletedGhostIcon);
	applyToggle(u"unlimitedLocalFolders"_q, OptionUnlimitedLocalFolders);
	applyToggle(u"ghostReadMessages"_q, OptionGhostReadMessages);
	applyToggle(u"ghostReadStories"_q, OptionGhostReadStories);
	applyToggle(u"ghostTyping"_q, OptionGhostTyping);
	applyToggle(u"ghostOnline"_q, OptionGhostOnline);
	applyToggle(u"ghostReadOnReply"_q, OptionGhostReadOnReply);
	applyToggle(u"ghostUsers"_q, OptionGhostUsers);
	applyToggle(u"ghostGroups"_q, OptionGhostGroups);
	applyToggle(u"ghostChannels"_q, OptionGhostChannels);
	applyToggle(u"hideShareButton"_q, OptionHideShareButton);
	applyToggle(u"hideStickerTime"_q, OptionHideStickerTime);
	applyToggle(u"hideReactions"_q, OptionHideReactions);
	applyToggle(u"showForwardDate"_q, OptionShowForwardDate);
	applyToggle(u"openLinksWithoutConfirm"_q, OptionOpenLinksWithoutConfirm);
	applyToggle(u"stripBotLinkParams"_q, OptionStripBotLinkParams);
	applyToggle(u"anonymizeFilenames"_q, OptionAnonymizeFilenames);
	applyToggle(u"sendLinksWithoutPreview"_q, OptionSendLinksWithoutPreview);
	applyToggle(u"quickRepeat"_q, OptionQuickRepeat);
	applyToggle(u"goToFirstMessage"_q, OptionGoToFirstMessage);
	applyToggle(u"skipOwnVoiceOnAutoplay"_q, OptionSkipOwnVoiceAutoplay);
	applyToggle(u"showIdAndDcInProfile"_q, OptionShowIdAndDcInProfile);
	applyToggle(u"showSecondsInMessages"_q, OptionShowSecondsInMessages);
	applyToggle(u"showVoiceFileSize"_q, OptionShowVoiceFileSize);
	applyToggle(u"addCommaAfterMention"_q, OptionAddCommaAfterMention);
	applyToggle(u"revealSpoilersImmediately"_q, OptionRevealSpoilersImmediately);
	applyToggle(u"hideSendAsButton"_q, OptionHideSendAsButton);
	applyToggle(u"hideSendGiftButton"_q, OptionHideSendGiftButton);
	applyToggle(u"disableGreetingSticker"_q, OptionDisableGreetingSticker);
	applyToggle(u"hideSimilarChannels"_q, OptionHideSimilarChannels);
	applyToggle(u"disableNumberRounding"_q, OptionDisableNumberRounding);
	applyToggle(u"stripExifOnSend"_q, OptionStripExifOnSend);
	applyToggle(u"disableQuickReaction"_q, OptionDisableQuickReaction);
	applyToggle(u"hidePhoneNumber"_q, OptionHidePhoneNumber);
	applyToggle(u"shareWithoutSound"_q, OptionShareWithoutSound);
	if (s.contains(u"bubbleRadius"_q)) {
		OptionBubbleRadius.set(std::clamp(s.value(u"bubbleRadius"_q).toInt(-1), -1, 32));
	}
	if (s.contains(u"avatarCorners"_q)) {
		OptionAvatarRadius.set(std::clamp(s.value(u"avatarCorners"_q).toInt(100), 0, 100));
	}
	applyToggle(u"recentOnlineDots"_q, OptionRecentOnlineDots);
	applyToggle(u"trackLastSeenLocally"_q, OptionTrackLastSeenLocally);
	applyToggle(u"disableCloudDrafts"_q, OptionDisableCloudDrafts);
	applyToggle(u"disableGlobalSearch"_q, OptionDisableGlobalSearch);
	applyToggle(u"openAsJson"_q, OptionOpenAsJson);
	applyToggle(u"localTranslate"_q, OptionLocalTranslate);
	applyToggle(u"hideOnlineCounter"_q, OptionHideOnlineCounter);
	applyToggle(u"hideBlockedMessages"_q, OptionHideBlockedMessages);
	applyToggle(u"hideSavedTags"_q, OptionHideSavedTags);
	applyToggle(u"showOwnAvatarInGroups"_q, OptionShowOwnAvatarInGroups);
	applyToggle(u"panguOnSend"_q, OptionPanguOnSend);
	applyToggle(u"panguOnReceive"_q, OptionPanguOnReceive);
	applyToggle(u"blockBotWebApps"_q, OptionBlockBotWebApps);
	applyToggle(u"blockBotHtmlWidgets"_q, OptionBlockBotHtmlWidgets);
	applyToggle(u"autoArchiveNonContacts"_q, OptionAutoArchiveNonContacts);
	applyToggle(u"hideAiButton"_q, base::options::lookup<bool>("hide-ai-button"));
	applyToggle(u"disableStories"_q, OptionDisableStories);
	applyToggle(u"classicUi"_q, OptionClassicUi);
	applyToggle(u"disableAnimations"_q, OptionDisableAnimations);
	applyToggle(u"bottomFolderTabs"_q, OptionBottomFolderTabs);
	applyToggle(u"hideAllChatsTab"_q, OptionHideAllChatsTab);
	applyToggle(u"sendWithoutFormatting"_q, OptionSendWithoutFormatting);
	applyToggle(u"nextUnreadShortcut"_q, OptionNextUnreadShortcut);
	applyToggle(u"boostNetworkSpeed"_q, OptionBoostNetworkSpeed);
	if (s.contains(u"voiceFilterMode"_q)) {
		const int m = std::clamp(s.value(u"voiceFilterMode"_q).toInt(0), 0, VoiceFilter::ModeCount - 1);
		OptionVoiceFilterMode.set(m);
		VoiceFilter::SetActiveMode(m);
	}
	if (s.contains(u"voiceTranscribeMode"_q)) {
		const int m = s.value(u"voiceTranscribeMode"_q).toInt(0);
		OptionVoiceTranscribeMode.set((m == 2) ? 2 : 0);
	}
	if (s.contains(u"sttModel"_q)) {
		OptionSttModel.set(s.value(u"sttModel"_q).toString());
	}
	if (s.contains(u"translateProvider"_q)) {
		OptionTranslateProvider.set(std::clamp(s.value(u"translateProvider"_q).toInt(0), 0, 2));
	}
	if (s.contains(u"translateTargetLang"_q)) {
		OptionTranslateTargetLang.set(s.value(u"translateTargetLang"_q).toString());
	}
	if (s.contains(u"translateModel"_q)) {
		OptionTranslateModel.set(s.value(u"translateModel"_q).toString());
	}
	if (s.contains(u"translatePrompt"_q)) {
		OptionTranslatePrompt.set(s.value(u"translatePrompt"_q).toString());
	}
	applyToggle(u"cfProxyHttp2"_q, OptionCfProxyHttp2);
	if (s.contains(u"activeTheme"_q)) {
		Novagram::ApplySyncThemeName(s.value(u"activeTheme"_q).toString());
	}
	applyToggle(u"tgWsProxyEnabled"_q, OptionTgWsProxyEnabled);
	if (s.contains(u"tgWsProxyPort"_q)) {
		const auto port = s.value(u"tgWsProxyPort"_q).toInt();
		if (port > 0 && port <= 65535) {
			OptionTgWsProxyPort.set(port);
		}
	}
	if (s.contains(u"adblockEnabled"_q)) {
		AdBlock::SetEnabled(s.value(u"adblockEnabled"_q).toBool());
	}
	if (s.contains(u"screenshotMode"_q)) {
		Privacy::SetScreenshotMode(s.value(u"screenshotMode"_q).toBool());
	}
	Core::App().saveSettingsDelayed();
}

namespace {

void StripSensitiveSyncKeys(QJsonObject &s) {
	for (const auto &k : {
		u"sttApiKey"_q,
		u"translateApiKey"_q,
		u"sttApiUrl"_q,
		u"translateApiUrl"_q,
		u"cfProxyDomain"_q,
		u"cfWorkerDomains"_q,
		u"tgWsDcMap"_q,
		u"emergencyProxy"_q,
		u"cfProxyEnabled"_q,
		u"cfProxyCustomDomain"_q,
		u"cfProxyHttp2"_q,
		u"cfWorkerEnabled"_q,
		u"tgWsProxyEnabled"_q,
		u"tgWsProxyPort"_q,
	}) {
		s.remove(k);
	}
}

void FilterAppearanceKeys(QJsonObject &s, bool syncSettings, bool syncAppearance) {
	const auto appKeys = {
		u"avatarCorners"_q,
		u"bubbleRadius"_q,
		u"activeTheme"_q,
		u"localEmojiStatus"_q,
		u"flatDesign"_q,
		u"classicUi"_q,
		u"disableAnimations"_q,
	};
	if (!syncAppearance) {
		for (const auto &k : appKeys) {
			s.remove(k);
		}
	}
	if (!syncSettings) {
		QJsonObject appOnly;
		for (const auto &k : appKeys) {
			if (s.contains(k)) {
				appOnly.insert(k, s.value(k));
			}
		}
		s = appOnly;
	}
}

int MergeSyncPayload(const QJsonObject &obj) {
	int changed = 0;
	if (OptionSyncTags.value() && obj.contains(u"tags"_q)) {
		const auto incoming = ReadTagMapObject(obj.value(u"tags"_q).toObject());
		ImportAndMergeTagsMap(incoming);
		changed += int(incoming.size());
		if (const auto session = Core::App().maybePrimarySession()) {
			for (auto it = incoming.begin(); it != incoming.end(); ++it) {
				if (const auto id = it.key().toLongLong(); id > 0) {
					if (const auto item = session->data().message(session->userPeerId(), MsgId(id))) {
						session->data().requestItemViewRefresh(item);
						session->data().notifyItemDataChange(item);
					}
				}
			}
		}
	}
	if (OptionSyncTags.value() && obj.contains(u"reactionTags"_q)) {
		EnsureTagsLoaded();
		const auto incoming = ReadTagMapObject(
			obj.value(u"reactionTags"_q).toObject());
		if (const auto added = MergeTagMap(gReactionTagsCache, incoming); added > 0) {
			SaveTagsFile();
			changed += added;
		}
		if (const auto session = Core::App().maybePrimarySession()) {
			for (auto it = incoming.begin(); it != incoming.end(); ++it) {
				const auto rawId = it.key().toLongLong();
				if (rawId <= 0) {
					continue;
				}
				const auto msgId = MsgId(rawId);
				if (const auto item = session->data().message(session->userPeerId(), msgId)) {
					const auto existingChosen = item->chosenReactions();
					const auto existingList = item->reactions();
					QVector<MTPReactionCount> mergedMtp;
					int order = 0;
					for (const auto &r : existingList) {
						if (r.id.paid()) {
							continue;
						}
						using Flag = MTPDreactionCount::Flag;
						mergedMtp.push_back(MTP_reactionCount(
							MTP_flags(r.my ? Flag::f_chosen_order : Flag(0)),
							MTP_int(r.my ? order++ : 0),
							Data::ReactionToMTP(r.id),
							MTP_int(std::max(1, r.count))));
					}
					bool needUpdate = false;
					for (const auto &tagKey : it.value()) {
						const auto tagId = Data::ReactionFromEntityData(tagKey);
						if (tagId.empty() || tagId.paid()) {
							continue;
						}
						if (!ranges::contains(existingChosen, tagId)) {
							needUpdate = true;
							const auto alreadyInList = ranges::any_of(existingList, [&](const Data::MessageReaction &r) {
								return r.id == tagId;
							});
							if (!alreadyInList) {
								mergedMtp.push_back(MTP_reactionCount(
									MTP_flags(MTPDreactionCount::Flag::f_chosen_order),
									MTP_int(order++),
									Data::ReactionToMTP(tagId),
									MTP_int(1)));
							}
							session->data().reactions().incrementMyTag(tagId, item->savedSublist());
						}
					}
					if (needUpdate) {
						const auto mtp = MTPMessageReactions(MTP_messageReactions(
							MTP_flags(MTPDmessageReactions::Flag::f_reactions_as_tags),
							MTP_vector<MTPReactionCount>(mergedMtp),
							MTP_vector<MTPMessagePeerReaction>(),
							MTP_vector<MTPMessageReactor>()));
						item->updateReactions(&mtp);
					}
				} else {
					session->api().requestMessageData(session->user(), msgId, [=] {
					});
				}
			}
		}
	}
	if (OptionSyncKeep.value()) {
		const auto accountId = CurrentSyncAccountId();
		if (obj.contains(u"keep"_q)) {
			changed += Keep::MergeJson(
				QJsonDocument(obj.value(u"keep"_q).toObject()).toJson(QJsonDocument::Compact));
		}
		if (obj.contains(u"ghost"_q)) {
			changed += Ghost::MergeJson(
				QJsonDocument(obj.value(u"ghost"_q).toObject()).toJson(QJsonDocument::Compact));
		}
		if (obj.contains(u"editHistory"_q)) {
			changed += EditHistory::MergeJson(
				QJsonDocument(obj.value(u"editHistory"_q).toArray()).toJson(QJsonDocument::Compact),
				accountId);
		}
		if (obj.contains(u"deleted"_q) || obj.contains(u"localDeleted"_q)) {
			changed += Deleted::MergeJson(obj, accountId);
		}
	}
	if (OptionSyncSettings.value() && obj.contains(u"adblockWhitelist"_q)) {
		for (const auto &v : obj.value(u"adblockWhitelist"_q).toArray()) {
			const auto id = v.isString()
				? v.toString().toULongLong()
				: uint64(v.toInteger());
			if (id != 0 && !AdBlock::IsWhitelisted(id)) {
				AdBlock::AddToWhitelist(id);
				++changed;
			}
		}
	}
	if (obj.contains(u"settings"_q)) {
		EnsureDesktopSettingsTsLoaded();
		const auto incomingSettingsTs = obj.value(u"settingsTs"_q).toInteger();
		const auto incomingAppearanceTs = obj.contains(u"appearanceTs"_q)
			? obj.value(u"appearanceTs"_q).toInteger()
			: incomingSettingsTs;
		const auto applySettings = OptionSyncSettings.value()
			&& incomingSettingsTs > gDesktopSettingsTs;
		const auto applyAppearance = OptionSyncAppearance.value()
			&& incomingAppearanceTs > gDesktopAppearanceTs;
		if (applySettings || applyAppearance) {
			auto s = obj.value(u"settings"_q).toObject();
			StripSensitiveSyncKeys(s);
			FilterAppearanceKeys(s, applySettings, applyAppearance);
			ApplySettingsJson(s);
			if (applySettings) {
				SaveDesktopSettingsTs(incomingSettingsTs);
			}
			if (applyAppearance) {
				SaveDesktopAppearanceTs(incomingAppearanceTs);
			}
			++changed;
		}
	}
	return changed;
}

QJsonObject BuildSyncPayload(qint64 sinceTs = 0, bool *truncatedOut = nullptr) {
	QJsonObject syncRoot;
	syncRoot.insert(u"status"_q, u"ok"_q);
	if (OptionSyncTags.value()) {
		EnsureTagsLoaded();
		if (const auto session = Core::App().maybePrimarySession()) {
			if (const auto history = session->data().historyLoaded(session->user())) {
				bool cacheUpdated = false;
				for (const auto &block : history->blocks) {
					for (const auto &view : block->messages) {
						const auto item = view->data();
						if (!IsServerMsgId(item->id)) {
							continue;
						}
						const auto chosen = item->chosenReactions();
						if (chosen.empty()) {
							continue;
						}
						const auto key = QString::number(item->id.bare);
						auto list = gReactionTagsCache.value(key);
						bool entryModified = false;
						for (const auto &tag : chosen) {
							const auto tagKey = Data::ReactionEntityData(tag);
							if (!tagKey.isEmpty() && !list.contains(tagKey)) {
								list.append(tagKey);
								entryModified = true;
							}
						}
						if (entryModified && !list.isEmpty()) {
							gReactionTagsCache.insert(key, list);
							cacheUpdated = true;
						}
					}
				}
				if (cacheUpdated) {
					SaveTagsFile();
				}
			}
		}
		syncRoot.insert(u"tags"_q, WriteTagMapObject(gTagsCache));
		syncRoot.insert(u"reactionTags"_q, WriteTagMapObject(gReactionTagsCache));
	}
	if (OptionSyncKeep.value()) {
		const auto accountId = CurrentSyncAccountId();
		syncRoot.insert(u"keep"_q, QJsonDocument::fromJson(Keep::ExportJson()).object());
		syncRoot.insert(u"ghost"_q, QJsonDocument::fromJson(Ghost::ExportJson()).object());
		syncRoot.insert(u"editHistory"_q, QJsonDocument::fromJson(EditHistory::ExportJson(accountId)).array());
		const auto deletedJson = Deleted::ExportJson(accountId);
		syncRoot.insert(u"deleted"_q, deletedJson.value(u"deleted"_q));
		syncRoot.insert(u"localDeleted"_q, deletedJson.value(u"localDeleted"_q));
	}
	if (OptionSyncSettings.value()) {
		QJsonArray wlArr;
		for (const auto id : AdBlock::Whitelist()) {
			wlArr.append(QString::number(id));
		}
		syncRoot.insert(u"adblockWhitelist"_q, wlArr);
	}
	if (OptionSyncSettings.value() || OptionSyncAppearance.value()) {
		EnsureDesktopSettingsTsLoaded();
		auto s = ExportSettingsJson();
		StripSensitiveSyncKeys(s);
		FilterAppearanceKeys(s, OptionSyncSettings.value(), OptionSyncAppearance.value());
		syncRoot.insert(u"settings"_q, s);
		const auto settingsTs = OptionSyncSettings.value() && OptionSyncAppearance.value()
			? std::max(gDesktopSettingsTs, gDesktopAppearanceTs)
			: OptionSyncSettings.value()
			? gDesktopSettingsTs
			: gDesktopAppearanceTs;
		syncRoot.insert(u"settingsTs"_q, settingsTs);
		if (OptionSyncAppearance.value()) {
			syncRoot.insert(u"appearanceTs"_q, gDesktopAppearanceTs);
		}
	}
	const auto truncated = FilterAndTrimKeepArrays(syncRoot, sinceTs);
	if (truncatedOut) {
		*truncatedOut = truncated;
	}
	return syncRoot;
}

[[nodiscard]] QByteArray DeriveSyncSubkey(const QString &secret, const char *purpose) {
	const auto input = QByteArray("novagram_sync_v1|") + purpose + '|' + secret.toUtf8();
	QByteArray key(32, Qt::Uninitialized);
	SHA256(
		reinterpret_cast<const unsigned char*>(input.constData()),
		size_t(input.size()),
		reinterpret_cast<unsigned char*>(key.data()));
	return key;
}

[[nodiscard]] QByteArray DeriveSyncEncKey(const QString &secret) {
	return DeriveSyncSubkey(secret, "enc");
}

[[nodiscard]] QByteArray DeriveSyncAuthKey(const QString &secret) {
	return DeriveSyncSubkey(secret, "auth");
}

[[nodiscard]] QByteArray MakeSyncNonce() {
	QByteArray raw(16, Qt::Uninitialized);
	base::RandomFill(raw.data(), raw.size());
	return raw.toHex();
}

[[nodiscard]] QByteArray BuildSyncAad(
		const QByteArray &direction,
		const QByteArray &method,
		const QByteArray &path,
		const QByteArray &requestNonce) {
	return direction + '|' + method.toUpper() + '|' + path + '|' + requestNonce;
}

[[nodiscard]] QByteArray SealSyncJson(
		const QJsonObject &obj,
		const QString &secret,
		const QByteArray &aad) {
	const auto plain = QJsonDocument(obj).toJson(QJsonDocument::Compact);
	if (secret.isEmpty()) {
		return {};
	}
	const auto key = DeriveSyncEncKey(secret);
	QByteArray nonce(12, Qt::Uninitialized);
	base::RandomFill(nonce.data(), nonce.size());
	QByteArray out(12 + plain.size() + 16, Qt::Uninitialized);
	std::memcpy(out.data(), nonce.constData(), 12);

	auto *ctx = EVP_CIPHER_CTX_new();
	int aadLen = 0, len1 = 0, len2 = 0;
	bool ok = ctx
		&& EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1
		&& EVP_EncryptInit_ex(
			ctx,
			nullptr,
			nullptr,
			reinterpret_cast<const unsigned char*>(key.constData()),
			reinterpret_cast<const unsigned char*>(nonce.constData())) == 1
		&& (aad.isEmpty() || EVP_EncryptUpdate(
			ctx,
			nullptr,
			&aadLen,
			reinterpret_cast<const unsigned char*>(aad.constData()),
			aad.size()) == 1)
		&& EVP_EncryptUpdate(
			ctx,
			reinterpret_cast<unsigned char*>(out.data()) + 12,
			&len1,
			reinterpret_cast<const unsigned char*>(plain.constData()),
			plain.size()) == 1
		&& EVP_EncryptFinal_ex(
			ctx,
			reinterpret_cast<unsigned char*>(out.data()) + 12 + len1,
			&len2) == 1
		&& EVP_CIPHER_CTX_ctrl(
			ctx,
			EVP_CTRL_GCM_GET_TAG,
			16,
			out.data() + 12 + len1 + len2) == 1;
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) {
		return {};
	}
	out.resize(12 + len1 + len2 + 16);
	QJsonObject wrap;
	wrap.insert(u"enc"_q, QString::fromLatin1(out.toBase64()));
	return QJsonDocument(wrap).toJson(QJsonDocument::Compact);
}

[[nodiscard]] std::optional<QJsonObject> OpenSyncJson(
		const QByteArray &raw,
		const QString &secret,
		const QByteArray &aad) {
	if (secret.isEmpty()) {
		return std::nullopt;
	}
	const auto doc = QJsonDocument::fromJson(raw);
	if (!doc.isObject()) {
		return std::nullopt;
	}
	const auto obj = doc.object();
	if (!obj.contains(u"enc"_q)) {
		return std::nullopt;
	}
	const auto blob = QByteArray::fromBase64(obj.value(u"enc"_q).toString().toLatin1());
	if (blob.size() < 12 + 16) {
		return std::nullopt;
	}
	const auto key = DeriveSyncEncKey(secret);
	const int cipherLen = blob.size() - 12 - 16;
	QByteArray plain(cipherLen, Qt::Uninitialized);
	QByteArray tag = blob.right(16);

	auto *ctx = EVP_CIPHER_CTX_new();
	int aadLen = 0, len1 = 0, len2 = 0;
	bool ok = ctx
		&& EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1
		&& EVP_DecryptInit_ex(
			ctx,
			nullptr,
			nullptr,
			reinterpret_cast<const unsigned char*>(key.constData()),
			reinterpret_cast<const unsigned char*>(blob.constData())) == 1
		&& (aad.isEmpty() || EVP_DecryptUpdate(
			ctx,
			nullptr,
			&aadLen,
			reinterpret_cast<const unsigned char*>(aad.constData()),
			aad.size()) == 1)
		&& EVP_DecryptUpdate(
			ctx,
			reinterpret_cast<unsigned char*>(plain.data()),
			&len1,
			reinterpret_cast<const unsigned char*>(blob.constData()) + 12,
			cipherLen) == 1
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, tag.data()) == 1
		&& EVP_DecryptFinal_ex(
			ctx,
			reinterpret_cast<unsigned char*>(plain.data()) + len1,
			&len2) == 1;
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) {
		return std::nullopt;
	}
	plain.resize(len1 + len2);
	const auto inner = QJsonDocument::fromJson(plain);
	return inner.isObject() ? std::optional<QJsonObject>(inner.object()) : std::nullopt;
}

[[nodiscard]] bool IsLocalSyncHost(const QString &host) {
	const auto clean = host.trimmed();
	if (clean.isEmpty() || clean.contains('@') || clean.contains('/') || clean.contains('?')) {
		return false;
	}
	const auto lower = clean.toLower();
	if (lower == u"localhost"_q || lower.endsWith(u".local"_q)) {
		return true;
	}
	QHostAddress addr;
	if (!addr.setAddress(clean)) {
		return false;
	}
	if (addr.isLoopback() || addr.isLinkLocal()) {
		return true;
	}
	if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
		const quint32 ip = addr.toIPv4Address();
		// RFC1918 (10/8, 172.16/12, 192.168/16) or CGNAT/Tailscale (100.64/10)
		return ((ip & 0xFF000000U) == 0x0A000000U)
			|| ((ip & 0xFFF00000U) == 0xAC100000U)
			|| ((ip & 0xFFFF0000U) == 0xC0A80000U)
			|| ((ip & 0xFFC00000U) == 0x64400000U);
	}
	if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
		const auto v6 = addr.toIPv6Address();
		return (v6.c[0] & 0xFE) == 0xFC; // fc00::/7 ULA
	}
	return false;
}

constexpr qint64 kSyncAuthWindowMs = 5 * 60'000LL;

QByteArray SyncAuthTag(
		const QString &secret,
		const QByteArray &method,
		const QByteArray &path,
		const QByteArray &body,
		const QByteArray &timestamp) {
	auto data = QByteArray();
	data += timestamp;
	data += '\n';
	data += method.toUpper();
	data += '\n';
	data += path;
	data += '\n';
	data += body;
	return QMessageAuthenticationCode::hash(
		data,
		DeriveSyncAuthKey(secret),
		QCryptographicHash::Sha256);
}

QString BuildSyncAuth(
		const QString &secret,
		const QByteArray &method,
		const QByteArray &path,
		const QByteArray &body) {
	const auto ts = QByteArray::number(QDateTime::currentMSecsSinceEpoch());
	const auto tag = SyncAuthTag(secret, method, path, body, ts);
	return QString::fromLatin1(ts + ':' + tag.toHex());
}

bool VerifySyncAuth(
		const QString &secret,
		const QByteArray &method,
		const QByteArray &path,
		const QByteArray &body,
		const QString &header) {
	if (secret.isEmpty() || header.isEmpty()) {
		return false;
	}
	const auto colon = header.indexOf(':');
	if (colon <= 0 || colon >= header.size() - 1) {
		return false;
	}
	const auto ts = header.left(colon).trimmed();
	const auto provided = header.mid(colon + 1).trimmed();
	bool ok = false;
	const auto tsMs = ts.toLongLong(&ok);
	if (!ok
		|| qAbs(QDateTime::currentMSecsSinceEpoch() - tsMs) > kSyncAuthWindowMs) {
		return false;
	}
	const auto expected = QString::fromLatin1(
		SyncAuthTag(secret, method, path, body, ts.toLatin1()).toHex());
	const auto providedLower = provided.toLower();
	if (!Novagram::ConstantTimeEquals(expected.toLatin1(), providedLower.toLatin1())) {
		return false;
	}
	// Reject replayed auth tags within the validity window.
	static constexpr auto kMaxSeenAuthTags = 1024;
	static std::map<QString, qint64> seenTags;
	static QMutex seenMutex;
	const auto now = QDateTime::currentMSecsSinceEpoch();
	QMutexLocker lock(&seenMutex);
	for (auto it = seenTags.begin(); it != seenTags.end();) {
		if (now - it->second > kSyncAuthWindowMs) {
			it = seenTags.erase(it);
		} else {
			++it;
		}
	}
	const auto canonicalTs = QString::number(tsMs);
	const auto replayKey = QString::fromLatin1(method.toUpper())
		+ ':'
		+ QString::fromUtf8(path)
		+ ':'
		+ canonicalTs
		+ ':'
		+ providedLower;
	if (seenTags.contains(replayKey)) {
		return false;
	}
	if (seenTags.size() >= kMaxSeenAuthTags) {
		auto oldest = seenTags.begin();
		for (auto it = std::next(oldest); it != seenTags.end(); ++it) {
			if (it->second < oldest->second) {
				oldest = it;
			}
		}
		seenTags.erase(oldest);
	}
	seenTags.emplace(replayKey, now);
	return true;
}

void SendHttpJsonBytes(
		QTcpSocket *socket,
		const QByteArray &data,
		const QByteArray &authHeader = {}) {
	QByteArray response;
	response.append("HTTP/1.1 200 OK\r\n");
	response.append("Content-Type: application/json; charset=utf-8\r\n");
	if (!authHeader.isEmpty()) {
		response.append("X-Novagram-Auth: " + authHeader + "\r\n");
	}
	response.append("Content-Length: " + QByteArray::number(data.size()) + "\r\n");
	response.append("Connection: close\r\n\r\n");
	response.append(data);
	socket->write(response);
	socket->disconnectFromHost();
}

void SendEncryptedJsonResponse(
		QTcpSocket *socket,
		const QJsonObject &root,
		const QString &secret,
		const QByteArray &method,
		const QByteArray &path,
		const QByteArray &requestNonce) {
	const auto data = SealSyncJson(
		root,
		secret,
		BuildSyncAad("res", method, path, requestNonce));
	if (data.isEmpty()) {
		socket->write("HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
		socket->disconnectFromHost();
		return;
	}
	SendHttpJsonBytes(
		socket,
		data,
		BuildSyncAuth(secret, method, path, data).toUtf8());
}

} // namespace

void SyncServer::onNewConnection() {
	while (_server->hasPendingConnections()) {
		auto socket = _server->nextPendingConnection();
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
		auto buffer = std::make_shared<QByteArray>();
		auto handled = std::make_shared<bool>(false);
		QTimer::singleShot(10000, socket, [socket, handled] {
			if (!*handled) {
				*handled = true;
				socket->abort();
			}
		});
		connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer, handled] {
			if (*handled) {
				return;
			}
			buffer->append(socket->readAll());
			if (buffer->size() > kMaxSyncBodyBytes + 64 * 1024) {
				*handled = true;
				socket->write("HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				socket->disconnectFromHost();
				return;
			}
			const auto headerEnd = buffer->indexOf("\r\n\r\n");
			if (headerEnd < 0) {
				return;
			}
			int contentLength = 0;
			bool lengthOk = true;
			bool chunked = false;
			const auto headerLines = buffer->left(headerEnd).split('\n');
			for (const auto &rawLine : headerLines) {
				const auto line = QString::fromUtf8(rawLine).trimmed();
				if (line.startsWith(u"Transfer-Encoding:"_q, Qt::CaseInsensitive)
					&& line.contains(u"chunked"_q, Qt::CaseInsensitive)) {
					chunked = true;
				} else if (line.startsWith(u"Content-Length:"_q, Qt::CaseInsensitive)) {
					contentLength = line.mid(15).trimmed().toInt(&lengthOk);
				}
			}
			if (chunked || !lengthOk || contentLength < 0 || contentLength > kMaxSyncBodyBytes) {
				*handled = true;
				socket->write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				socket->disconnectFromHost();
				return;
			}
			if (buffer->size() < headerEnd + 4 + contentLength) {
				return;
			}
			*handled = true;
			processSocket(socket, *buffer);
		});
	}
}

void SyncServer::processSocket(QTcpSocket *socket, const QByteArray &raw) {
	const auto headerEnd = raw.indexOf("\r\n\r\n");
	if (headerEnd < 0) {
		socket->disconnectFromHost();
		return;
	}
	const auto headers = raw.left(headerEnd);
	const auto firstLineEnd = headers.indexOf("\r\n");
	const auto requestLine = QString::fromUtf8(
		firstLineEnd >= 0 ? headers.left(firstLineEnd) : headers).trimmed();
	const auto parts = requestLine.split(' ');
	if (parts.size() < 2) {
		socket->disconnectFromHost();
		return;
	}
	const auto method = parts[0].toUpper();
	const auto url = QUrl(parts[1]);
	QString incomingAuth;
	QString incomingNonce;
	int contentLength = 0;
	for (const auto &rawLine : headers.split('\n')) {
		const auto line = QString::fromUtf8(rawLine).trimmed();
		if (line.startsWith(u"X-Novagram-Auth:"_q, Qt::CaseInsensitive)) {
			incomingAuth = line.mid(16).trimmed();
		} else if (line.startsWith(u"X-Novagram-Nonce:"_q, Qt::CaseInsensitive)) {
			incomingNonce = line.mid(17).trimmed();
		} else if (line.startsWith(u"Content-Length:"_q, Qt::CaseInsensitive)) {
			contentLength = line.mid(15).trimmed().toInt();
		}
	}

	const auto path = url.path();
	const auto methodBytes = method.toUtf8();
	const auto pathBytes = path.toUtf8();
	const auto nonceBytes = incomingNonce.toUtf8();
	const auto body = (contentLength >= 0)
		? raw.mid(headerEnd + 4, contentLength)
		: raw.mid(headerEnd + 4);
	if (_secret.isEmpty()
		|| !VerifySyncAuth(
			_secret,
			methodBytes,
			pathBytes,
			body,
			incomingAuth)) {
		static auto lastRejectLogMs = qint64(0);
		const auto nowMs = QDateTime::currentMSecsSinceEpoch();
		if (nowMs - lastRejectLogMs >= 5000) {
			lastRejectLogMs = nowMs;
			addLog(u"Отклонён запрос %1 от %2 (неверная подпись)"_q
				.arg(path, socket->peerAddress().toString()));
		}
		const auto res = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
		socket->write(res);
		socket->disconnectFromHost();
		return;
	}
	if (nonceBytes.isEmpty()) {
		socket->write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
		socket->disconnectFromHost();
		return;
	}
	const auto reqAad = BuildSyncAad("req", methodBytes, pathBytes, nonceBytes);

	const auto urlQuery = QUrlQuery(url.query());
	auto sinceTs = KeepDetail::JsonInt64(urlQuery.queryItemValue(u"since"_q));

	if (path == u"/api/sync"_q) {
		int changed = 0;
		if (method == u"POST"_q) {
			const auto decrypted = OpenSyncJson(body, _secret, reqAad);
			if (!decrypted) {
				socket->write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				socket->disconnectFromHost();
				return;
			}
			if (sinceTs <= 0 && decrypted->contains(u"since"_q)) {
				sinceTs = KeepDetail::JsonInt64(decrypted->value(u"since"_q));
			}
			changed = MergeSyncPayload(*decrypted);
		}
		Deleted::Apply(Core::App().maybePrimarySession());
		auto peerIp = socket->peerAddress().toString();
		if (peerIp.startsWith(u"::ffff:"_q)) {
			peerIp = peerIp.mid(7);
		}
		if (!peerIp.isEmpty()) {
			const auto keepsPort = _lastPeer.startsWith(peerIp + u':')
				|| _lastPeer.startsWith(u"["_q + peerIp + u"]:"_q);
			if (!keepsPort) {
				_lastPeer = NormalizePeerHostPort(peerIp);
				auto out = QSaveFile(DataFilePath(u"novagram_sync_peer"_q));
				if (out.open(QIODevice::WriteOnly)) {
					out.write(_lastPeer.toUtf8());
					out.commit();
				}
			}
		}
		_syncedEvents.fire(int(changed));
		addLog(u"Входящая синхронизация (/api/sync) от %1: обновлено %2"_q
			.arg(peerIp)
			.arg(changed));
		bool truncated = false;
		const auto respPayload = BuildSyncPayload(sinceTs, &truncated);
		if (truncated) {
			addLog(u"Внимание: ответ /api/sync обрезан до лимита размера (передайте since для дозагрузки)"_q);
		}
		SendEncryptedJsonResponse(socket, respPayload, _secret, methodBytes, pathBytes, nonceBytes);
		return;
	}

	// /api/keep exchanges the per-chat overrides for keeping deleted and edited messages with the
	// Android client. Same pairing secret as the tag sync, different payload.
	if (path == u"/api/keep"_q) {
		const auto accountId = CurrentSyncAccountId();
		if (method == u"POST"_q) {
			const auto decrypted = OpenSyncJson(body, _secret, reqAad);
			if (!decrypted) {
				socket->write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				socket->disconnectFromHost();
				return;
			}
			const auto root = *decrypted;
			if (sinceTs <= 0 && root.contains(u"since"_q)) {
				sinceTs = KeepDetail::JsonInt64(root.value(u"since"_q));
			}
			const auto incoming = root.value(u"keep"_q).toObject();
			auto changed = Keep::MergeJson(
				QJsonDocument(incoming).toJson(QJsonDocument::Compact));
			if (root.contains(u"deleted"_q) || root.contains(u"localDeleted"_q)) {
				changed += Deleted::MergeJson(root, accountId);
			}
			if (root.contains(u"editHistory"_q)) {
				changed += EditHistory::MergeJson(
					QJsonDocument(root.value(u"editHistory"_q).toArray()).toJson(QJsonDocument::Compact),
					accountId);
			}
			Deleted::Apply(Core::App().maybePrimarySession());
			_syncedEvents.fire(int(changed));
		}
		QJsonObject keepRoot;
		keepRoot.insert(u"status"_q, u"ok"_q);
		keepRoot.insert(u"keep"_q, QJsonDocument::fromJson(Keep::ExportJson()).object());
		const auto keepDeletedJson = Deleted::ExportJson(accountId);
		keepRoot.insert(u"deleted"_q, keepDeletedJson.value(u"deleted"_q));
		keepRoot.insert(u"localDeleted"_q, keepDeletedJson.value(u"localDeleted"_q));
		keepRoot.insert(u"editHistory"_q, QJsonDocument::fromJson(EditHistory::ExportJson(accountId)).array());
		if (FilterAndTrimKeepArrays(keepRoot, sinceTs)) {
			addLog(u"Внимание: ответ /api/keep обрезан до лимита размера (передайте since для дозагрузки)"_q);
		}
		SendEncryptedJsonResponse(socket, keepRoot, _secret, methodBytes, pathBytes, nonceBytes);
		return;
	}

	if (method == u"POST"_q) {
		const auto decrypted = OpenSyncJson(body, _secret, reqAad);
		if (!decrypted) {
			socket->write("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
			socket->disconnectFromHost();
			return;
		}
		const auto obj = decrypted->value(u"tags"_q).toObject();
		QMap<QString, QStringList> incoming;
		for (auto it = obj.begin(); it != obj.end(); ++it) {
			QStringList list;
			if (it.value().isArray()) {
				for (const auto &v : it.value().toArray()) {
					list.append(v.toString());
				}
			}
			if (!list.isEmpty()) {
				incoming.insert(it.key(), list);
			}
		}
		ImportAndMergeTagsMap(incoming);
		_syncedEvents.fire(int(incoming.size()));
		addLog(u"Синхронизация тегов (/api/tags) от %1: %2"_q
			.arg(socket->peerAddress().toString())
			.arg(incoming.size()));
	}

	// Always respond with current tags map
	const auto currentMap = ExportAllTagsMap();
	QJsonObject root;
	root.insert(u"status"_q, u"ok"_q);
	QJsonObject tagsObj;
	for (auto it = currentMap.begin(); it != currentMap.end(); ++it) {
		QJsonArray arr;
		for (const auto &t : it.value()) {
			arr.append(t);
		}
		tagsObj.insert(it.key(), arr);
	}
	root.insert(u"tags"_q, tagsObj);
	SendEncryptedJsonResponse(socket, root, _secret, methodBytes, pathBytes, nonceBytes);
}

void SyncServer::syncWithPeer(
		const QString &hostPort,
		const QString &peerSecret,
		Fn<void(bool ok, QString message)> done) {
	auto target = hostPort.trimmed();
	auto sec = peerSecret.trimmed();
	if (target.startsWith(u"owpg://"_q, Qt::CaseInsensitive)) {
		const auto parsed = QUrl(target);
		const auto q = QUrlQuery(parsed.query());
		const auto ip = q.queryItemValue(u"ip"_q);
		const auto p = q.queryItemValue(u"port"_q);
		const auto s = q.queryItemValue(u"secret"_q);
		if (!ip.isEmpty()) {
			target = p.isEmpty() ? ip : (ip + u":"_q + p);
		}
		if (!s.isEmpty()) {
			sec = s;
		}
	}
	if (target.isEmpty()) {
		if (done) done(false, u"Не указан адрес"_q);
		return;
	}
	auto hostOnly = target;
	int port = kDefaultSyncPort;
	if (target.startsWith('[')) {
		const auto parsed = QUrl(u"http://"_q + target);
		if (!parsed.isValid() || parsed.host().isEmpty()) {
			if (done) done(false, u"Некорректный адрес"_q);
			return;
		}
		hostOnly = parsed.host();
		if (parsed.port() > 0) {
			port = parsed.port();
		}
	} else if (const auto colon = target.lastIndexOf(':'); colon > 0) {
		bool ok = false;
		const int p = target.mid(colon + 1).toInt(&ok);
		if (!ok || p <= 0 || p > 65535) {
			if (done) done(false, u"Некорректный порт"_q);
			return;
		}
		port = p;
		hostOnly = target.left(colon);
	}
	if (!IsLocalSyncHost(hostOnly)) {
		addLog(u"Отклонена синхронизация с не-LAN адресом: %1"_q.arg(hostOnly));
		if (done) done(false, u"Разрешены только локальные/VPN адреса"_q);
		return;
	}
	target = hostOnly.contains(':')
		? u"[%1]:%2"_q.arg(hostOnly).arg(port)
		: u"%1:%2"_q.arg(hostOnly).arg(port);
	if (sec.isEmpty() && target == _lastPeer) {
		sec = _lastPeerSecret;
	}
	if (sec.isEmpty()) {
		if (done) done(false, u"Укажите секрет пары"_q);
		return;
	}
	if (!_nam) {
		_nam = new QNetworkAccessManager(this);
	}
	const auto url = QUrl(u"http://%1/api/sync"_q.arg(target));
	const auto reqNonce = MakeSyncNonce();
	const auto methodBytes = QByteArray("POST");
	const auto pathBytes = QByteArray("/api/sync");
	bool truncated = false;
	const auto outboundPayload = BuildSyncPayload(0, &truncated);
	if (truncated) {
		addLog(u"Внимание: исходящий пакет синхронизации обрезан до лимита размера"_q);
	}
	const auto payload = SealSyncJson(
		outboundPayload,
		sec,
		BuildSyncAad("req", methodBytes, pathBytes, reqNonce));
	if (payload.isEmpty()) {
		if (done) done(false, u"Ошибка шифрования синхронизации"_q);
		return;
	}
	QNetworkRequest req(url);
	req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json; charset=utf-8"_q);
	req.setRawHeader("X-Novagram-Nonce", reqNonce);
	req.setRawHeader("X-Novagram-Auth", BuildSyncAuth(
		sec,
		methodBytes,
		pathBytes,
		payload).toUtf8());
	req.setTransferTimeout(6000);
	addLog(u"Запуск синхронизации с %1..."_q.arg(target));
	auto *reply = _nam->post(req, payload);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError) {
			const auto err = reply->errorString();
			addLog(u"Ошибка синхронизации с %1: %2"_q.arg(target, err));
			if (done) done(false, err);
			return;
		}
		const auto raw = reply->read(kMaxSyncBodyBytes + 1);
		if (raw.size() > kMaxSyncBodyBytes) {
			addLog(u"Слишком большой ответ от %1"_q.arg(target));
			if (done) done(false, u"Слишком большой ответ"_q);
			return;
		}
		const auto respAuth = QString::fromLatin1(reply->rawHeader("X-Novagram-Auth"));
		if (!VerifySyncAuth(sec, methodBytes, pathBytes, raw, respAuth)) {
			addLog(u"Неподписанный ответ от %1"_q.arg(target));
			if (done) done(false, u"Неверная подпись ответа"_q);
			return;
		}
		const auto decrypted = OpenSyncJson(
			raw,
			sec,
			BuildSyncAad("res", methodBytes, pathBytes, reqNonce));
		if (!decrypted) {
			addLog(u"Некорректный/незашифрованный ответ от %1"_q.arg(target));
			if (done) done(false, u"Не удалось расшифровать ответ"_q);
			return;
		}
		const auto changed = MergeSyncPayload(*decrypted);
		_lastPeer = target;
		_lastPeerSecret = sec;
		auto peerOut = QSaveFile(DataFilePath(u"novagram_sync_peer"_q));
		if (peerOut.open(QIODevice::WriteOnly)) {
			peerOut.write(_lastPeer.toUtf8());
			peerOut.commit();
		}
		const auto secretPath = DataFilePath(u"novagram_sync_peer_secret"_q);
		WriteSecretFile(secretPath, _lastPeerSecret.toUtf8());
		Deleted::Apply(Core::App().maybePrimarySession());
		_syncedEvents.fire(int(changed));
		addLog(u"Синхронизация с %1 завершена: обновлено %2"_q.arg(target).arg(changed));
		if (done) done(true, u"Обновлено элементов: %1"_q.arg(changed));
	});
}

} // namespace Novagram::Tags
