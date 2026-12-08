/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_tags.h"
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"
#include "novagram/novagram_keep.h"
#include "novagram/novagram_privacy.h"

#include "base/random.h"
#include "core/application.h"
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QNetworkInterface>

#include <memory>

namespace Novagram::Tags {
namespace {

QMap<QString, QStringList> gTagsCache;
bool gTagsCacheLoaded = false;

QString TagsFilePath() {
	return DataFilePath(u"novagram_local_tags.json"_q);
}

const QMap<QString, QStringList> &LoadTags() {
	if (gTagsCacheLoaded) {
		return gTagsCache;
	}
	QMap<QString, QStringList> result;
	auto file = QFile(TagsFilePath());
	if (file.open(QIODevice::ReadOnly)) {
		const auto doc = QJsonDocument::fromJson(file.readAll());
		if (doc.isObject()) {
			const auto root = doc.object();
			const auto tagsObj = root.value(u"tags"_q).toObject();
			for (auto it = tagsObj.begin(); it != tagsObj.end(); ++it) {
				QStringList list;
				if (it.value().isArray()) {
					for (const auto &val : it.value().toArray()) {
						list.append(val.toString());
					}
				}
				if (!list.isEmpty()) {
					result.insert(it.key(), list);
				}
			}
		}
	}
	gTagsCache = result;
	gTagsCacheLoaded = true;
	return gTagsCache;
}

void SaveTags(const QMap<QString, QStringList> &map) {
	gTagsCache = map;
	gTagsCacheLoaded = true;
	const auto path = TagsFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		QJsonObject root;
		QJsonObject tagsObj;
		for (auto it = map.begin(); it != map.end(); ++it) {
			QJsonArray arr;
			for (const auto &tag : it.value()) {
				arr.append(tag);
			}
			tagsObj.insert(it.key(), arr);
		}
		root.insert(u"tags"_q, tagsObj);
		file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
		file.commit();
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
	const auto map = LoadTags();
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

QMap<QString, QStringList> ExportAllTagsMap() {
	return LoadTags();
}

void ImportAndMergeTagsMap(const QMap<QString, QStringList> &incoming) {
	auto current = LoadTags();
	for (auto it = incoming.begin(); it != incoming.end(); ++it) {
		auto list = current.value(it.key());
		for (const auto &tag : it.value()) {
			const auto trimmed = tag.trimmed();
			if (!trimmed.isEmpty() && !list.contains(trimmed)) {
				list.append(trimmed);
			}
		}
		current.insert(it.key(), list);
	}
	SaveTags(current);
}

SyncServer &SyncServer::Instance() {
	static SyncServer instance;
	return instance;
}

SyncServer::SyncServer() {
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
	QDir().mkpath(QFileInfo(secretPath).absolutePath());
	auto out = QSaveFile(secretPath);
	if (out.open(QIODevice::WriteOnly)) {
		out.write(_secret.toUtf8());
		out.commit();
	}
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
	return _server->listen(QHostAddress::AnyIPv4, _port);
}

void SyncServer::stop() {
	if (_server) {
		_server->close();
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
	return u"owpg://synctags?ip=%1&port=%2&secret=%3"_q
		.arg(localAddress())
		.arg(_port)
		.arg(_secret);
}

namespace {

constexpr auto kMaxSyncBodyBytes = 4 * 1024 * 1024;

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
	return s;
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
	if (s.contains(u"adblockEnabled"_q)) {
		AdBlock::SetEnabled(s.value(u"adblockEnabled"_q).toBool());
	}
	if (s.contains(u"screenshotMode"_q)) {
		Privacy::SetScreenshotMode(s.value(u"screenshotMode"_q).toBool());
	}
	Core::App().saveSettingsDelayed();
}

void SendJsonResponse(QTcpSocket *socket, const QJsonObject &root) {
	const auto data = QJsonDocument(root).toJson(QJsonDocument::Compact);
	QByteArray response;
	response.append("HTTP/1.1 200 OK\r\n");
	response.append("Content-Type: application/json; charset=utf-8\r\n");
	response.append("Content-Length: " + QByteArray::number(data.size()) + "\r\n");
	response.append("Connection: close\r\n\r\n");
	response.append(data);
	socket->write(response);
	socket->disconnectFromHost();
}

bool ConstantTimeEquals(const QByteArray &a, const QByteArray &b) {
	if (a.size() != b.size()) {
		return false;
	}
	unsigned char diff = 0;
	for (int i = 0; i < a.size(); ++i) {
		diff |= static_cast<unsigned char>(a[i] ^ b[i]);
	}
	return diff == 0;
}

} // namespace

void SyncServer::onNewConnection() {
	while (_server->hasPendingConnections()) {
		auto socket = _server->nextPendingConnection();
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
		auto buffer = std::make_shared<QByteArray>();
		auto handled = std::make_shared<bool>(false);
		connect(socket, &QTcpSocket::readyRead, [this, socket, buffer, handled] {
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
			const auto headerLines = buffer->left(headerEnd).split('\n');
			for (const auto &rawLine : headerLines) {
				const auto line = QString::fromUtf8(rawLine).trimmed();
				if (line.startsWith(u"Content-Length:"_q, Qt::CaseInsensitive)) {
					contentLength = line.mid(15).trimmed().toInt();
					break;
				}
			}
			if (contentLength < 0 || contentLength > kMaxSyncBodyBytes) {
				*handled = true;
				socket->write("HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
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
	const auto query = QUrlQuery(url.query());
	const auto incomingSecret = query.queryItemValue(u"secret"_q);

	int contentLength = 0;
	for (const auto &rawLine : headers.split('\n')) {
		const auto line = QString::fromUtf8(rawLine).trimmed();
		if (line.startsWith(u"Content-Length:"_q, Qt::CaseInsensitive)) {
			contentLength = line.mid(15).trimmed().toInt();
			break;
		}
	}

	if (!ConstantTimeEquals(incomingSecret.toUtf8(), _secret.toUtf8())) {
		const auto res = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
		socket->write(res);
		socket->disconnectFromHost();
		return;
	}

	const auto path = url.path();
	const auto body = (contentLength > 0)
		? raw.mid(headerEnd + 4, contentLength)
		: raw.mid(headerEnd + 4);

	if (path == u"/api/sync"_q) {
		int changed = 0;
		static qint64 desktopSettingsTs = 0;
		if (method == u"POST"_q) {
			const auto doc = QJsonDocument::fromJson(body);
			if (doc.isObject()) {
				const auto obj = doc.object();
				if (obj.contains(u"tags"_q)) {
					const auto tagsObj = obj.value(u"tags"_q).toObject();
					QMap<QString, QStringList> incoming;
					for (auto it = tagsObj.begin(); it != tagsObj.end(); ++it) {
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
					changed += int(incoming.size());
				}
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
						QJsonDocument(obj.value(u"editHistory"_q).toArray()).toJson(QJsonDocument::Compact));
				}
				if (obj.contains(u"adblockWhitelist"_q)) {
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
				const auto incomingTs = obj.value(u"settingsTs"_q).toInteger();
				if (obj.contains(u"settings"_q) && incomingTs > desktopSettingsTs) {
					ApplySettingsJson(obj.value(u"settings"_q).toObject());
					desktopSettingsTs = incomingTs;
					++changed;
				}
			}
		}
		_syncedEvents.fire(int(changed));

		QJsonObject syncRoot;
		syncRoot.insert(u"status"_q, u"ok"_q);
		const auto currentMap = ExportAllTagsMap();
		QJsonObject tagsObj;
		for (auto it = currentMap.begin(); it != currentMap.end(); ++it) {
			QJsonArray arr;
			for (const auto &t : it.value()) {
				arr.append(t);
			}
			tagsObj.insert(it.key(), arr);
		}
		syncRoot.insert(u"tags"_q, tagsObj);
		syncRoot.insert(u"keep"_q, QJsonDocument::fromJson(Keep::ExportJson()).object());
		syncRoot.insert(u"ghost"_q, QJsonDocument::fromJson(Ghost::ExportJson()).object());
		syncRoot.insert(u"editHistory"_q, QJsonDocument::fromJson(EditHistory::ExportJson()).array());
		QJsonArray wlArr;
		for (const auto id : AdBlock::Whitelist()) {
			wlArr.append(QString::number(id));
		}
		syncRoot.insert(u"adblockWhitelist"_q, wlArr);
		syncRoot.insert(u"settings"_q, ExportSettingsJson());
		syncRoot.insert(u"settingsTs"_q, desktopSettingsTs);
		SendJsonResponse(socket, syncRoot);
		return;
	}

	// /api/keep exchanges the per-chat overrides for keeping deleted and edited messages with the
	// Android client. Same pairing secret as the tag sync, different payload.
	if (path == u"/api/keep"_q) {
		if (method == u"POST"_q) {
			const auto doc = QJsonDocument::fromJson(body);
			if (doc.isObject()) {
				const auto incoming = doc.object().value(u"keep"_q).toObject();
				const auto changed = Keep::MergeJson(
					QJsonDocument(incoming).toJson(QJsonDocument::Compact));
				_syncedEvents.fire(int(changed));
			}
		}
		QJsonObject keepRoot;
		keepRoot.insert(u"status"_q, u"ok"_q);
		keepRoot.insert(u"keep"_q, QJsonDocument::fromJson(Keep::ExportJson()).object());
		const auto keepData = QJsonDocument(keepRoot).toJson(QJsonDocument::Compact);

		QByteArray keepResponse;
		keepResponse.append("HTTP/1.1 200 OK\r\n");
		keepResponse.append("Content-Type: application/json; charset=utf-8\r\n");
		keepResponse.append("Content-Length: " + QByteArray::number(keepData.size()) + "\r\n");
		keepResponse.append("Connection: close\r\n\r\n");
		keepResponse.append(keepData);
		socket->write(keepResponse);
		socket->disconnectFromHost();
		return;
	}

	if (method == u"POST"_q) {
		const auto doc = QJsonDocument::fromJson(body);
		if (doc.isObject()) {
			const auto obj = doc.object().value(u"tags"_q).toObject();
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
		}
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
	const auto responseData = QJsonDocument(root).toJson(QJsonDocument::Compact);

	QByteArray response;
	response.append("HTTP/1.1 200 OK\r\n");
	response.append("Content-Type: application/json; charset=utf-8\r\n");
	response.append("Content-Length: " + QByteArray::number(responseData.size()) + "\r\n");
	response.append("Connection: close\r\n\r\n");
	response.append(responseData);

	socket->write(response);
	socket->disconnectFromHost();
}

} // namespace Novagram::Tags
