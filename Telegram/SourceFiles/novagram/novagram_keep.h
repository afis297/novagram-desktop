/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QMap>
#include <QtCore/QSet>

struct FullMsgId;
struct PeerId;
class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Archive {
struct Snapshot;
} // namespace Novagram::Archive

namespace Novagram::Keep {

// Per-chat overrides for keeping deleted and edited messages, the desktop half of the
// NovagramKeepConfig on Android. Chats without an entry inherit the global switches
// (OptionSaveDeletedMessages / OptionSaveEditedMessages), so the sets only hold exceptions.
//
// The three sets are stored in tdata/novagram_keep.json and exchanged with the phone over the
// pairing server on /api/keep.

void Load();
void Save();

enum class Scope {
	User = 0,
	Group = 1,
	Channel = 2,
};

[[nodiscard]] bool KeepDeleted(quint64 dialogId, Scope scope, qint64 topicId = 0);
[[nodiscard]] bool KeepEdited(quint64 dialogId, Scope scope, qint64 topicId = 0);

enum class Mode {
	Inherit = 0,
	Always = 1,
	Never = 2,
};

// topicId == 0 addresses the whole chat; non-zero rules apply to one forum/bot-forum topic
// and fall back to the chat-level rule when no topic override is set.
[[nodiscard]] Mode GetMode(quint64 dialogId, qint64 topicId = 0);
void SetMode(quint64 dialogId, Mode mode, qint64 topicId = 0);
void SetDeletedOverride(quint64 dialogId, std::optional<bool> allow, qint64 topicId = 0);
void SetEditedOverride(quint64 dialogId, std::optional<bool> allow, qint64 topicId = 0);
[[nodiscard]] std::optional<bool> GetDeletedOverride(quint64 dialogId, qint64 topicId = 0);
[[nodiscard]] std::optional<bool> GetEditedOverride(quint64 dialogId, qint64 topicId = 0);

// Compact JSON in the shape Android expects: {"always":[...],"deleted_off":[...],"edited_off":[...]}
[[nodiscard]] QByteArray ExportJson();
// Merges incoming JSON; local entries win on conflict. Returns the number of chats changed.
int MergeJson(const QByteArray &json);

} // namespace Novagram::Keep

namespace Novagram::Deleted {

// Kept deleted messages and the tombstones created when the user removes one of
// them. Both sets are stored in tdata/novagram_deleted.json and exchanged with
// the phone over the pairing server.
void Load();
void Save();
void BeginBatch();
void EndBatch();

void MarkKept(FullMsgId id, qint64 accountId = 0);
void MarkLocalDeleted(FullMsgId id, qint64 accountId = 0);
[[nodiscard]] bool IsKept(FullMsgId id, qint64 accountId = 0);
[[nodiscard]] bool IsLocallyDeleted(FullMsgId id, qint64 accountId = 0);

// Text content of a kept message. It lets the desktop restore a deleted
// message after a restart even though the server no longer returns it.
void StoreContent(
	FullMsgId id,
	const QString &text,
	qint32 date,
	quint64 from,
	bool out,
	bool post,
	qint64 accountId = 0);

// Stores a full snapshot (text with entities, media metadata, forward/reply,
// topic/group, views, etc.) for a kept deleted message.
void StoreItem(HistoryItem *item);
void StoreSnapshot(FullMsgId id, const Archive::Snapshot &snapshot);
[[nodiscard]] bool HasForPeer(quint64 peerId, qint64 accountId = 0);
void ShowDeletedBox(
	not_null<Window::SessionController*> controller,
	quint64 peerId,
	qint64 topicId = -1);
int ClearForPeer(quint64 peerId, qint64 topicId = -1, qint64 accountId = 0);

// Compact JSON: {"deleted":[{"p":"<peer>","m":<msg>,"t":<ts>}],"localDeleted":[...]}
[[nodiscard]] QJsonObject ExportJson(qint64 accountId = 0);
int MergeJson(const QJsonObject &json, qint64 accountId = 0);

// Applies stored markers to a loaded session: kept messages are marked as
// deleted, tombstones are removed from the chat and from the local storage.
void Apply(Main::Session *session);

// Same for one peer, called when its history slice finishes loading.
void ApplyForPeer(Main::Session *session, PeerId peer);

} // namespace Novagram::Deleted

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Keep {

void ShowConfigBox(not_null<Window::SessionController*> controller);

} // namespace Novagram::Keep

namespace Novagram::Ghost {

[[nodiscard]] bool ShouldGhost(
	quint64 dialogId,
	Keep::Scope scope,
	quint64 accountId = 0);
[[nodiscard]] Keep::Mode GetMode(quint64 dialogId);
void SetMode(quint64 dialogId, Keep::Mode mode);
[[nodiscard]] Keep::Mode GetAccountMode(quint64 userId);
void SetAccountMode(quint64 userId, Keep::Mode mode);
[[nodiscard]] QByteArray ExportJson();
int MergeJson(const QByteArray &json);

} // namespace Novagram::Ghost

namespace Novagram::EditHistory {

void Load();
void Record(
	quint64 peerId,
	int64 msgId,
	const QString &oldText,
	TimeId editDate,
	qint64 accountId = 0);
void RecordItem(HistoryItem *item);
[[nodiscard]] bool Has(quint64 peerId, int64 msgId, qint64 accountId = 0);
[[nodiscard]] QByteArray ExportJson(qint64 accountId = 0);
int MergeJson(const QByteArray &json, qint64 accountId = 0);
void ShowBox(
	not_null<Window::SessionController*> controller,
	quint64 peerId,
	int64 msgId,
	const QString &currentText);

} // namespace Novagram::EditHistory
