/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_tags.h"
#include "novagram/novagram_paths.h"
#include "novagram/novagram_keep.h"

#include "core/application.h"
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QRandomGenerator>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QNetworkInterface>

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
	const auto val = QRandomGenerator::global()->generate();
	_secret = QString::number(val, 16);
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

void SyncServer::onNewConnection() {
	while (_server->hasPendingConnections()) {
		auto socket = _server->nextPendingConnection();
		connect(socket, &QTcpSocket::readyRead, [this, socket] {
			processSocket(socket);
		});
	}
}

void SyncServer::processSocket(QTcpSocket *socket) {
	if (!socket->canReadLine()) {
		return;
	}
	const auto requestLine = QString::fromUtf8(socket->readLine()).trimmed();
	const auto parts = requestLine.split(' ');
	if (parts.size() < 2) {
		socket->close();
		return;
	}
	const auto method = parts[0].toUpper();
	const auto url = QUrl(parts[1]);
	const auto query = QUrlQuery(url.query());
	const auto incomingSecret = query.queryItemValue(u"secret"_q);

	// Read headers
	int contentLength = 0;
	while (socket->canReadLine()) {
		const auto line = QString::fromUtf8(socket->readLine()).trimmed();
		if (line.isEmpty()) break;
		if (line.startsWith(u"Content-Length:"_q, Qt::CaseInsensitive)) {
			contentLength = line.mid(15).trimmed().toInt();
		}
	}

	if (incomingSecret != _secret) {
		const auto res = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n";
		socket->write(res);
		socket->disconnectFromHost();
		return;
	}

	const auto path = url.path();

	// /api/keep exchanges the per-chat overrides for keeping deleted and edited messages with the
	// Android client. Same pairing secret as the tag sync, different payload.
	if (path == u"/api/keep"_q) {
		if (method == u"POST"_q) {
			const auto keepBody = contentLength > 0 ? socket->read(contentLength) : socket->readAll();
			const auto doc = QJsonDocument::fromJson(keepBody);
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
		QByteArray body;
		if (contentLength > 0) {
			body = socket->read(contentLength);
		} else {
			body = socket->readAll();
		}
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
	response.append("Access-Control-Allow-Origin: *\r\n");
	response.append("Content-Length: " + QByteArray::number(responseData.size()) + "\r\n");
	response.append("Connection: close\r\n\r\n");
	response.append(responseData);

	socket->write(response);
	socket->disconnectFromHost();
}

} // namespace Novagram::Tags
