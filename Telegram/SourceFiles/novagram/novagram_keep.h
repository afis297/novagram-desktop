/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QMap>
#include <QtCore/QSet>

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

[[nodiscard]] bool KeepDeleted(quint64 dialogId);
[[nodiscard]] bool KeepEdited(quint64 dialogId);
[[nodiscard]] bool KeepDeleted(quint64 dialogId, Scope scope);
[[nodiscard]] bool KeepEdited(quint64 dialogId, Scope scope);

enum class Mode {
	Inherit = 0,
	Always = 1,
	Never = 2,
};

[[nodiscard]] Mode GetMode(quint64 dialogId);
void SetMode(quint64 dialogId, Mode mode);
void SetDeletedOverride(quint64 dialogId, std::optional<bool> allow);
void SetEditedOverride(quint64 dialogId, std::optional<bool> allow);
[[nodiscard]] std::optional<bool> GetDeletedOverride(quint64 dialogId);
[[nodiscard]] std::optional<bool> GetEditedOverride(quint64 dialogId);
[[nodiscard]] bool HasOverride(quint64 dialogId);

// Compact JSON in the shape Android expects: {"always":[...],"deleted_off":[...],"edited_off":[...]}
[[nodiscard]] QByteArray ExportJson();
// Merges incoming JSON; local entries win on conflict. Returns the number of chats changed.
int MergeJson(const QByteArray &json);

[[nodiscard]] const QSet<quint64> &AlwaysSet();
[[nodiscard]] const QSet<quint64> &DeletedOffSet();
[[nodiscard]] const QSet<quint64> &EditedOffSet();

} // namespace Novagram::Keep

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Keep {

void ShowConfigBox(not_null<Window::SessionController*> controller);

} // namespace Novagram::Keep

namespace Novagram::Ghost {

[[nodiscard]] bool ShouldGhost(quint64 dialogId, Keep::Scope scope);
[[nodiscard]] Keep::Mode GetMode(quint64 dialogId);
void SetMode(quint64 dialogId, Keep::Mode mode);
[[nodiscard]] QByteArray ExportJson();
int MergeJson(const QByteArray &json);

} // namespace Novagram::Ghost

namespace Novagram::EditHistory {

void Record(quint64 peerId, int64 msgId, const QString &oldText, TimeId editDate);
[[nodiscard]] bool Has(quint64 peerId, int64 msgId);
[[nodiscard]] QByteArray ExportJson();
int MergeJson(const QByteArray &json);
void ShowBox(
	not_null<Window::SessionController*> controller,
	quint64 peerId,
	int64 msgId,
	const QString &currentText);

} // namespace Novagram::EditHistory
