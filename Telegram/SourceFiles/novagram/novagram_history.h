/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "ui/text/text_entity.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QVector>

class HistoryItem;
class DocumentData;

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Archive {

struct Snapshot {
	qint64 accountId = 0;
	qint64 peerId = 0; // signed Telegram chat id, as used on the wire
	qint64 messageId = 0;
	qint64 topicId = 0;
	qint64 groupedId = 0;
	qint64 fromId = 0;
	qint32 date = 0;
	qint32 editDate = 0;
	qint32 views = 0;
	qint32 forwards = 0;
	bool out = false;
	bool post = false;
	QString postAuthor;
	QString text;
	QJsonArray entities;
	QString mediaPath;
	QString thumbPath;
	QString mediaType;
	QString mediaKind;
	QString mimeType;
	QString mediaTitle;
	qint32 mediaDuration = 0;
	qint32 mediaWidth = 0;
	qint32 mediaHeight = 0;
	qint64 fwdFromId = 0;
	QString fwdName;
	qint32 fwdDate = 0;
	QString fwdPostAuthor;
	qint64 replyPeerId = 0;
	qint64 replyMessageId = 0;
	qint64 replyTopId = 0;
	bool replyForumTopic = false;
	qint32 createdAt = 0;
};

struct DeletedRecord {
	qint64 accountId = 0;
	qint64 peerId = 0;
	qint64 messageId = 0;
	qint64 topicId = 0;
	qint64 markerTs = 0;
	bool localDeleted = false;
	Snapshot snapshot;
};

struct DeletedMarkerRow {
	qint64 accountId = 0;
	qint64 peerId = 0;
	qint64 messageId = 0;
	qint64 topicId = 0;
	qint64 markerTs = 0;
	bool localDeleted = false;
	bool hasContent = false;
};

struct EditedRecord {
	qint64 id = 0;
	qint64 accountId = 0;
	qint64 peerId = 0;
	qint64 messageId = 0;
	qint64 topicId = 0;
	qint32 editDate = 0;
	qint32 createdAt = 0;
	Snapshot snapshot;
};

[[nodiscard]] qint64 CurrentAccountId();
[[nodiscard]] QString SerializeEntities(const EntitiesInText &entities);
[[nodiscard]] EntitiesInText ParseEntities(const QString &json);
[[nodiscard]] QJsonArray EntitiesToJson(const EntitiesInText &entities);
[[nodiscard]] EntitiesInText EntitiesFromJson(const QJsonArray &array);
[[nodiscard]] Snapshot Capture(HistoryItem *item);
[[nodiscard]] QJsonObject ToJson(const Snapshot &snapshot);
[[nodiscard]] Snapshot FromJson(const QJsonObject &json);
[[nodiscard]] TextWithEntities ParseText(const Snapshot &snapshot);
[[nodiscard]] QString FormatTime(qint32 timestamp);

// Media kind ("photo", "voice", "round", "gif", "sticker", "image", "document")
// matching the Android snapshot format.
[[nodiscard]] QString DocumentMediaKind(DocumentData *document);
[[nodiscard]] QString DeletedMediaDir();
[[nodiscard]] bool IsDeletedArchivePath(const QString &path);
[[nodiscard]] QString FindDeletedMedia(
	const Snapshot &snapshot,
	qint64 accountId,
	qint64 peerId,
	qint64 messageId);
void RemoveDeletedMediaFiles(
	qint64 accountId,
	qint64 peerId,
	qint64 messageId);
void PruneDeletedMediaDir(qint64 maxBytes = 500LL * 1024 * 1024);

// SQLite storage (tdata/novagram_history.db).
void Initialize();
void BeginBatch();
void EndBatch();
void SaveDeletedMarker(
	qint64 accountId,
	qint64 peerId,
	qint64 messageId,
	qint64 topicId,
	qint64 markerTs,
	bool localDeleted,
	const Snapshot *snapshot = nullptr);
[[nodiscard]] QVector<DeletedMarkerRow> AllDeletedMarkers(qint64 accountId = 0);
[[nodiscard]] QVector<DeletedRecord> AllDeletedRecords(qint64 accountId = 0);
[[nodiscard]] QVector<DeletedRecord> QueryDeleted(
	qint64 accountId,
	qint64 peerId,
	qint64 topicId,
	const QString &search,
	int offset,
	int limit);
[[nodiscard]] bool HasDeletedForPeer(qint64 accountId, qint64 peerId);
int ClearDeleted(qint64 accountId, qint64 peerId, qint64 topicId);
bool UpdateDeletedMediaPath(
	qint64 accountId,
	qint64 peerId,
	qint64 messageId,
	const QString &path);

qint64 AddEditedRevision(const Snapshot &snapshot);
bool DeleteEditedRevision(qint64 id);
[[nodiscard]] QVector<EditedRecord> QueryEdits(
	qint64 accountId,
	qint64 peerId,
	qint64 messageId,
	const QString &search,
	int offset,
	int limit);
[[nodiscard]] QVector<EditedRecord> AllEditedRecords(qint64 accountId);
[[nodiscard]] bool HasEdits(qint64 accountId, qint64 peerId, qint64 messageId);

// UI viewers.
void ShowDeletedBox(
	not_null<Window::SessionController*> controller,
	qint64 accountId,
	qint64 peerId,
	qint64 topicId);
void ShowEditHistoryBox(
	not_null<Window::SessionController*> controller,
	qint64 accountId,
	qint64 peerId,
	qint64 messageId,
	const QString &currentText);

} // namespace Novagram::Archive
