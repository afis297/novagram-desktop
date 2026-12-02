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

[[nodiscard]] bool KeepDeleted(quint64 dialogId);
[[nodiscard]] bool KeepEdited(quint64 dialogId);

enum class Mode {
	Inherit = 0,
	Always = 1,
	Never = 2,
};

[[nodiscard]] Mode GetMode(quint64 dialogId);
void SetMode(quint64 dialogId, Mode mode);
[[nodiscard]] bool HasOverride(quint64 dialogId);

// Compact JSON in the shape Android expects: {"always":[...],"deleted_off":[...],"edited_off":[...]}
[[nodiscard]] QByteArray ExportJson();
// Merges incoming JSON; local entries win on conflict. Returns the number of chats changed.
int MergeJson(const QByteArray &json);

[[nodiscard]] const QSet<quint64> &AlwaysSet();
[[nodiscard]] const QSet<quint64> &DeletedOffSet();
[[nodiscard]] const QSet<quint64> &EditedOffSet();

} // namespace Novagram::Keep
