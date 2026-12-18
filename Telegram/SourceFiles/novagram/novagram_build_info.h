/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QString>

namespace Novagram::BuildInfo {

[[nodiscard]] QString Version();
[[nodiscard]] QString Commit();
[[nodiscard]] bool Dirty();
[[nodiscard]] QString BuildTime();
[[nodiscard]] QString ExecutablePath();
[[nodiscard]] QString ExecutableSha256();
[[nodiscard]] QString Report(const QString &executableSha256 = QString());

} // namespace Novagram::BuildInfo
