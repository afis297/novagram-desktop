/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Novagram {

// Resource path of the bundled Novagram dark theme.
[[nodiscard]] QString NightThemePath();

// True when the currently applied theme is the Novagram one.
[[nodiscard]] bool NightThemeApplied();

// Black & Green custom theme.
[[nodiscard]] QString BlackGreenThemePath();
[[nodiscard]] bool BlackGreenThemeApplied();

// End-4 Rice Integration (Material You wallpaper theming)
[[nodiscard]] QString End4ColorsJsonPath();
[[nodiscard]] QString End4ThemePath();
[[nodiscard]] bool End4Available();
[[nodiscard]] bool End4SyncApplied();
[[nodiscard]] bool End4SyncEnabled();
void SetEnd4SyncEnabled(bool enabled);
bool GenerateAndApplyEnd4Theme();
void StartEnd4Watcher();
void CheckEnd4SyncStartup();

} // namespace Novagram
