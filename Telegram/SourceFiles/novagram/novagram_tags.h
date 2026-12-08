/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "data/data_msg_id.h"
#include <rpl/event_stream.h>
#include <rpl/producer.h>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QObject>
#include <QtCore/QMap>
#include <vector>

class QTcpServer;
class QTcpSocket;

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
[[nodiscard]] QMap<QString, QStringList> ExportAllTagsMap();
void ImportAndMergeTagsMap(const QMap<QString, QStringList> &incoming);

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

	[[nodiscard]] rpl::producer<int> syncedEvents() const {
		return _syncedEvents.events();
	}

private:
	SyncServer();
	~SyncServer();

	void onNewConnection();
	void processSocket(QTcpSocket *socket, const QByteArray &raw);

	QTcpServer *_server = nullptr;
	quint16 _port = 24545;
	QString _secret;
	rpl::event_stream<int> _syncedEvents;
};

} // namespace Novagram::Tags
