/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>
#include <QtGui/QColor>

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

// Noctalia Shell Integration (palette from GTK colors.css)
[[nodiscard]] QString NoctaliaThemePath();
[[nodiscard]] bool NoctaliaAvailable();
[[nodiscard]] bool NoctaliaSyncApplied();
[[nodiscard]] bool NoctaliaSyncEnabled();
void SetNoctaliaSyncEnabled(bool enabled);
bool GenerateAndApplyNoctaliaTheme();
void StartNoctaliaWatcher();
void CheckNoctaliaSyncStartup();

// Contrasting color for the "recently online" dot that stays distinct from
// the theme accent and background in every theme.
[[nodiscard]] QColor RecentOnlineDotColor(
	const QColor &onlineColor,
	const QColor &background);

bool ApplyForkTheme(const QString &id);
[[nodiscard]] QString CurrentSyncThemeName();
bool ApplySyncThemeName(const QString &name);

} // namespace Novagram
