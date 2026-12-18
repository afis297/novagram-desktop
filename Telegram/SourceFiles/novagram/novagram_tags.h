/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/basic_types.h"
#include "data/data_msg_id.h"
#include <rpl/event_stream.h>
#include <rpl/producer.h>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QObject>
#include <QtCore/QMap>
#include <vector>

class QTcpServer;
class QTcpSocket;
class QNetworkAccessManager;
class QTimer;
class History;
class HistoryItem;
class PeerData;

namespace Data {
struct ReactionId;
} // namespace Data

namespace Novagram::Tags {

struct TagInfo {
	QString name;
	int count = 0;
};

void SetMessageTags(MsgId msgId, const QStringList &tags);
[[nodiscard]] QStringList GetMessageTags(MsgId msgId);
[[nodiscard]] bool HasAnyTags(MsgId msgId);
[[nodiscard]] std::vector<TagInfo> GetAllTags();
[[nodiscard]] std::vector<MsgId> GetMessagesByTag(const QString &tag);
void SetReactionTag(MsgId msgId, const QString &tagKey, bool added);
[[nodiscard]] QStringList GetReactionTagsForMessage(MsgId msgId);
[[nodiscard]] QMap<QString, int> GetAllReactionTagCounts();
[[nodiscard]] std::vector<MsgId> GetMessagesByReactionTags(const QStringList &tagKeys);
[[nodiscard]] std::vector<not_null<HistoryItem*>> CollectLocalReactionTagMatches(
	History *history,
	PeerData *savedPeer,
	const std::vector<Data::ReactionId> &tags,
	const QString &query,
	std::vector<MsgId> *missingIds = nullptr);
[[nodiscard]] QMap<QString, QStringList> ExportAllTagsMap();
void ImportAndMergeTagsMap(const QMap<QString, QStringList> &incoming);
[[nodiscard]] QJsonObject ExportSettingsJson();
void ApplySettingsJson(const QJsonObject &s);
void TouchSettingsTimestamp();

class SyncServer final : public QObject {
public:
	static SyncServer &Instance();

	bool start(quint16 port = 24545);
	void stop();
	[[nodiscard]] bool isRunning() const;
	[[nodiscard]] quint16 port() const;
	[[nodiscard]] QString localAddress() const;
	[[nodiscard]] QString secret() const;
	[[nodiscard]] QString pairingQrString() const;
	[[nodiscard]] QString logsText() const;
	[[nodiscard]] QString lastPeer() const;
	void refreshLocalState();
	void clearLogs();
	void syncWithPeer(
		const QString &hostPort,
		const QString &peerSecret,
		Fn<void(bool ok, QString message)> done);

	[[nodiscard]] rpl::producer<int> syncedEvents() const {
		return _syncedEvents.events();
	}
	[[nodiscard]] rpl::producer<> logsChanged() const {
		return _logsChanged.events();
	}

private:
	SyncServer();
	~SyncServer();

	void addLog(const QString &entry);
	void onNewConnection();
	void processSocket(QTcpSocket *socket, const QByteArray &raw);

	QTcpServer *_server = nullptr;
	QNetworkAccessManager *_nam = nullptr;
	QTimer *_syncTimer = nullptr;
	qint64 _lastAutoSyncMs = 0;
	quint16 _port = 24545;
	QString _secret;
	QString _lastPeer;
	QString _lastPeerSecret;
	QStringList _logs;
	rpl::event_stream<int> _syncedEvents;
	rpl::event_stream<> _logsChanged;
};

} // namespace Novagram::Tags
