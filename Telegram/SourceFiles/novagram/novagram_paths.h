/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

namespace Novagram {

// Returns the working-directory path of a data file.
//
// The fork used to store its data in "owpengram*" files. To keep existing
// installations working after the rename, the first call for a given name
// moves (or copies) the legacy file to the new name, so tags, privacy
// settings, adblock state and scanner sources survive the update.
[[nodiscard]] QString DataFilePath(const QString &name);

// Overwrites small files (<= maxOverwriteBytes) with zeros before deleting.
void EraseFileSecure(const QString &path, qint64 maxOverwriteBytes = -1);

// Constant-time equality for secret tokens/hashes.
[[nodiscard]] bool ConstantTimeEquals(const QByteArray &a, const QByteArray &b);

} // namespace Novagram
