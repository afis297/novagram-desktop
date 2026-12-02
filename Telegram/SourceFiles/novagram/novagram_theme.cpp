/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "novagram/novagram_theme.h"

#include "base/zlib_help.h"
#include "core/application.h"
#include "window/themes/window_theme.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <unordered_map>
#include <memory>

namespace Novagram {
namespace {

std::unique_ptr<QFileSystemWatcher> _end4Watcher;

QString End4EnabledConfigPath() {
	return cWorkingDir() + u"tdata/novagram_end4.enabled"_q;
}

} // namespace

QString NightThemePath() {
	return u":/gui/novagram-night.tdesktop-theme"_q;
}

bool NightThemeApplied() {
	return Window::Theme::Background()->themeObject().pathAbsolute
		== NightThemePath();
}

QString BlackGreenThemePath() {
	return u":/gui/black-green.tdesktop-theme"_q;
}

bool BlackGreenThemeApplied() {
	return Window::Theme::Background()->themeObject().pathAbsolute
		== BlackGreenThemePath();
}

QString End4ColorsJsonPath() {
	const auto stateHome = qEnvironmentVariable("XDG_STATE_HOME");
	const auto baseState = !stateHome.isEmpty()
		? stateHome
		: (QDir::homePath() + u"/.local/state"_q);
	const auto path = baseState + u"/quickshell/user/generated/colors.json"_q;
	if (QFileInfo::exists(path)) {
		return path;
	}
	return QDir::homePath() + u"/.local/state/quickshell/user/generated/colors.json"_q;
}

QString End4ThemePath() {
	return cWorkingDir() + u"tdata/end4-rice.tdesktop-theme"_q;
}

bool End4Available() {
	return QFileInfo::exists(End4ColorsJsonPath());
}

bool End4SyncApplied() {
	return Window::Theme::Background()->themeObject().pathAbsolute
		== End4ThemePath();
}

bool End4SyncEnabled() {
	return QFile::exists(End4EnabledConfigPath());
}

void SetEnd4SyncEnabled(bool enabled) {
	const auto path = End4EnabledConfigPath();
	if (enabled) {
		QFile f(path);
		if (f.open(QIODevice::WriteOnly)) {
			f.write("1\n");
			f.close();
		}
		StartEnd4Watcher();
	} else {
		QFile::remove(path);
		_end4Watcher = nullptr;
	}
}

bool GenerateAndApplyEnd4Theme() {
	const auto colorsPath = End4ColorsJsonPath();
	QFile jsonFile(colorsPath);
	if (!jsonFile.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto doc = QJsonDocument::fromJson(jsonFile.readAll());
	jsonFile.close();
	if (!doc.isObject()) {
		return false;
	}
	const auto m3 = doc.object();

	const auto colorOr = [&](const char *key, const QString &fallback) {
		const auto val = m3.value(key).toString();
		return val.isEmpty() ? fallback : val;
	};

	const auto bg = colorOr("background", u"#13140d"_q);
	const auto surface = colorOr("surface", bg);
	const auto surfaceContainer = colorOr("surface_container", u"#1f2019"_q);
	const auto surfaceContainerHigh = colorOr("surface_container_high", u"#292b23"_q);
	const auto surfaceContainerHighest = colorOr("surface_container_highest", u"#34352d"_q);
	const auto surfaceContainerLowest = colorOr("surface_container_lowest", u"#0d0f08"_q);

	const auto primary = colorOr("primary", u"#bccf81"_q);
	const auto primaryContainer = colorOr("primary_container", u"#3e4c0c"_q);
	const auto primaryFixed = colorOr("primary_fixed", primary);
	const auto inversePrimary = colorOr("inverse_primary", primaryContainer);
	const auto onPrimary = colorOr("on_primary", u"#293500"_q);

	const auto secondary = colorOr("secondary", u"#c4caa9"_q);
	const auto secondaryContainer = colorOr("secondary_container", u"#444930"_q);

	const auto tertiary = colorOr("tertiary", u"#a1d0c6"_q);
	const auto onSurface = colorOr("on_surface", u"#e4e3d7"_q);
	const auto onSurfaceVariant = colorOr("on_surface_variant", u"#c7c8b8"_q);
	const auto outline = colorOr("outline", u"#909284"_q);
	const auto error = colorOr("error", u"#ffb4ab"_q);

	auto overrides = std::unordered_map<QString, QString>{
		// Surfaces & Windows
		{ u"windowBg"_q, surface },
		{ u"windowBgOver"_q, surfaceContainerHigh },
		{ u"windowBgRipple"_q, surfaceContainerHighest },
		{ u"dialogsBg"_q, surface },
		{ u"dialogsBgOver"_q, surfaceContainer },
		{ u"dialogsBgActive"_q, surfaceContainerHigh },
		{ u"dialogsRippleBg"_q, surfaceContainerHigh },
		{ u"dialogsRippleBgActive"_q, surfaceContainerHighest },
		{ u"sideBarBg"_q, surfaceContainerLowest },
		{ u"sideBarBgActive"_q, surfaceContainerHigh },
		{ u"historyComposeAreaBg"_q, surfaceContainer },
		{ u"toastBg"_q, surfaceContainerHighest },
		{ u"toastFg"_q, onSurface },
		{ u"notificationBg"_q, surfaceContainerHigh },
		{ u"introBg"_q, surface },
		{ u"boxBg"_q, surfaceContainer },
		{ u"lightButtonBg"_q, surfaceContainer },
		{ u"lightButtonBgOver"_q, surfaceContainerHigh },

		// Top Bar, Search Field & Menus (fixes blue header and blue search bar)
		{ u"topBarBg"_q, surface },
		{ u"filterInputInactiveBg"_q, surfaceContainerHigh },
		{ u"filterInputActiveBg"_q, surfaceContainerHighest },
		{ u"filterInputBorderFg"_q, surfaceContainerHigh },
		{ u"searchedBarBg"_q, surfaceContainer },
		{ u"searchedBarFg"_q, onSurfaceVariant },
		{ u"titleBg"_q, surface },
		{ u"titleBgActive"_q, surface },
		{ u"titleButtonBgOver"_q, surfaceContainerHigh },
		{ u"titleButtonBgActive"_q, surface },
		{ u"titleButtonBgActiveOver"_q, surfaceContainerHigh },
		{ u"titleButtonCloseBgActive"_q, surface },
		{ u"menuBg"_q, surfaceContainer },
		{ u"menuBgRipple"_q, surfaceContainerHigh },
		{ u"boxSearchBg"_q, surfaceContainerHigh },
		{ u"emojiPanCategories"_q, surfaceContainer },
		{ u"contactsBg"_q, surface },
		{ u"contactsBgOver"_q, surfaceContainer },
		{ u"sideBarBgRipple"_q, surfaceContainerHigh },
		{ u"botKbBg"_q, surfaceContainerHigh },
		{ u"historyUnreadBarBg"_q, surfaceContainerHigh },
		{ u"historyUnreadBarFg"_q, u"#ffffff"_q },
		{ u"historyToDownBg"_q, surfaceContainerHigh },
		{ u"historyToDownBgOver"_q, surfaceContainerHighest },
		{ u"tooltipBg"_q, surfaceContainerHighest },
		{ u"tooltipBorderFg"_q, surfaceContainerHighest },

		// Bottom bar & Channel mute/unmute notification controls
		{ u"historyComposeButtonBg"_q, surfaceContainerHigh },
		{ u"historyComposeButtonBgOver"_q, surfaceContainerHighest },
		{ u"historyComposeButtonBgRipple"_q, surfaceContainerHighest },
		{ u"historyPinnedBg"_q, surfaceContainer },
		{ u"historyPinnedTitleFg"_q, primaryFixed },
		{ u"historyPinnedFg"_q, onSurface },
		{ u"msgServiceBg"_q, surfaceContainerHigh },
		{ u"msgServiceFg"_q, onSurface },

		// Message Bubbles
		{ u"msgInBg"_q, surfaceContainer },
		{ u"msgInBgSelected"_q, surfaceContainerHigh },
		{ u"msgOutBg"_q, primaryContainer },
		{ u"msgOutBgSelected"_q, secondaryContainer },

		// Primary Text
		{ u"windowFg"_q, onSurface },
		{ u"windowFgOver"_q, onSurface },
		{ u"windowBoldFg"_q, onSurface },
		{ u"windowBoldFgOver"_q, onSurface },
		{ u"windowFgActive"_q, u"#ffffff"_q },
		{ u"historyTextInFg"_q, onSurface },
		{ u"historyTextInFgSelected"_q, onSurface },
		{ u"historyTextOutFg"_q, onSurface },
		{ u"historyTextOutFgSelected"_q, u"#ffffff"_q },
		{ u"dialogsNameFg"_q, onSurface },
		{ u"dialogsNameFgActive"_q, onSurface },
		{ u"dialogsNameFgOver"_q, onSurface },
		{ u"boxTextFg"_q, onSurface },
		{ u"boxTitleFg"_q, onSurface },
		{ u"historyComposeAreaFg"_q, onSurface },
		{ u"introTitleFg"_q, onSurface },

		// Secondary / Subtext
		{ u"windowSubTextFg"_q, onSurfaceVariant },
		{ u"windowSubTextFgOver"_q, onSurfaceVariant },
		{ u"dialogsTextFg"_q, onSurfaceVariant },
		{ u"dialogsTextFgActive"_q, onSurfaceVariant },
		{ u"dialogsTextFgOver"_q, onSurfaceVariant },
		{ u"introDescriptionFg"_q, onSurfaceVariant },
		{ u"historyComposeIconFg"_q, onSurfaceVariant },
		{ u"dialogsDateFg"_q, outline },
		{ u"dialogsDateFgActive"_q, outline },
		{ u"dialogsDateFgOver"_q, outline },
		{ u"dialogsTextFgService"_q, outline },
		{ u"dialogsTextFgServiceActive"_q, outline },
		{ u"dialogsTextFgServiceOver"_q, outline },
		{ u"msgInDateFg"_q, outline },
		{ u"msgInDateFgSelected"_q, outline },
		{ u"msgOutDateFg"_q, onSurfaceVariant },
		{ u"msgOutDateFgSelected"_q, onSurface },
		{ u"boxTitleAdditionalFg"_q, outline },

		// Accent 1 (Primary) — high-contrast primaryFixed for active text
		{ u"windowBgActive"_q, primary },
		{ u"activeButtonBg"_q, primary },
		{ u"activeButtonBgOver"_q, primaryFixed },
		{ u"activeButtonBgRipple"_q, primaryContainer },
		{ u"activeButtonFg"_q, u"#ffffff"_q },
		{ u"activeButtonFgOver"_q, u"#ffffff"_q },
		{ u"windowActiveTextFg"_q, primaryFixed },
		{ u"historyComposeIconFgOver"_q, primaryFixed },
		{ u"dialogsUnreadBg"_q, inversePrimary },
		{ u"dialogsUnreadBgActive"_q, inversePrimary },
		{ u"dialogsUnreadBgOver"_q, primaryContainer },
		{ u"dialogsUnreadFg"_q, u"#ffffff"_q },
		{ u"dialogsUnreadFgActive"_q, u"#ffffff"_q },
		{ u"dialogsUnreadFgOver"_q, u"#ffffff"_q },
		{ u"dialogsVerifiedIconBg"_q, primary },
		{ u"dialogsVerifiedIconBgActive"_q, primary },
		{ u"dialogsVerifiedIconBgOver"_q, primary },
		{ u"sideBarBadgeBg"_q, inversePrimary },
		{ u"sideBarBadgeBgMuted"_q, surfaceContainerHighest },

		// Secondary Accents
		{ u"lightButtonFg"_q, tertiary },
		{ u"lightButtonFgOver"_q, tertiary },
		{ u"dialogsUnreadBgMuted"_q, surfaceContainerHighest },
		{ u"dialogsUnreadBgMutedActive"_q, surfaceContainerHighest },
		{ u"dialogsUnreadBgMutedOver"_q, surfaceContainerHigh },

		// Statuses & Links
		{ u"boxTextFgGood"_q, tertiary },
		{ u"boxTextFgError"_q, error },
		{ u"attentionButtonFg"_q, error },
		{ u"attentionButtonFgOver"_q, error },
		{ u"activeLineFgError"_q, error },
		{ u"introErrorFg"_q, error },
		{ u"historyLinkInFg"_q, tertiary },
		{ u"historyLinkInFgSelected"_q, tertiary },
		{ u"historyLinkOutFg"_q, secondary },
		{ u"historyLinkOutFgSelected"_q, secondary },
		{ u"mediaviewTextLinkFg"_q, tertiary },
		{ u"msgInReplyBarColor"_q, primary },
		{ u"msgInReplyBarSelColor"_q, primary },
		{ u"msgOutReplyBarColor"_q, tertiary },
		{ u"msgOutReplyBarSelColor"_q, tertiary },
		{ u"msgInMonoFg"_q, onSurface },
		{ u"msgInMonoFgSelected"_q, onSurface },
		{ u"msgOutMonoFg"_q, onSurface },
		{ u"msgOutMonoFgSelected"_q, onSurface },
		{ u"sideBarTextFg"_q, onSurfaceVariant },
		{ u"sideBarTextFgActive"_q, onSurface },
		{ u"sideBarIconFg"_q, onSurfaceVariant },
		{ u"sideBarIconFgActive"_q, onSurface },
	};

	QFile baseThemeFile(u":/gui/night.tdesktop-theme"_q);
	if (!baseThemeFile.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto baseThemeBytes = baseThemeFile.readAll();
	baseThemeFile.close();

	zlib::FileToRead reader(baseThemeBytes);
	const auto colorsData = reader.readFileContent("colors.tdesktop-theme", 0, 1024 * 1024);
	reader.close();

	if (colorsData.isEmpty()) {
		return false;
	}

	// Generate solid dark background image matching rice (eliminates the default blue background)
	QImage bgImage(16, 16, QImage::Format_ARGB32);
	bgImage.fill(QColor(surfaceContainerLowest));
	QByteArray bgData;
	{
		QBuffer bgBuffer(&bgData);
		bgBuffer.open(QIODevice::WriteOnly);
		bgImage.save(&bgBuffer, "PNG");
	}

	if (bgData.isEmpty() || colorsData.isEmpty()) {
		return false;
	}

	const auto origLines = QString::fromUtf8(colorsData).split('\n');
	auto outLines = QStringList();
	outLines.reserve(origLines.size());

	static const auto lineRegex = QRegularExpression(
		u"^(\\s*)([A-Za-z0-9_]+)(\\s*:\\s*)([^;]+)(;.*)$"_q);

	for (const auto &line : origLines) {
		const auto match = lineRegex.match(line);
		if (match.hasMatch()) {
			const auto key = match.captured(2);
			const auto it = overrides.find(key);
			if (it != overrides.end()) {
				outLines.append(
					match.captured(1)
					+ key
					+ u": "_q
					+ it->second
					+ match.captured(5));
				continue;
			}
		}
		outLines.append(line);
	}

	const auto newColors = outLines.join('\n').toUtf8();

	zlib::FileToWrite writer;
	zip_fileinfo zfi = { { 0, 0, 0, 0, 0, 0 }, 0, 0, 0 };
	writer.openNewFile(
		"background.png",
		&zfi,
		nullptr,
		0,
		nullptr,
		0,
		nullptr,
		Z_DEFLATED,
		Z_DEFAULT_COMPRESSION);
	writer.writeInFile(bgData.constData(), bgData.size());
	writer.closeFile();

	writer.openNewFile(
		"colors.tdesktop-theme",
		&zfi,
		nullptr,
		0,
		nullptr,
		0,
		nullptr,
		Z_DEFLATED,
		Z_DEFAULT_COMPRESSION);
	writer.writeInFile(newColors.constData(), newColors.size());
	writer.closeFile();
	writer.close();

	const auto targetPath = End4ThemePath();
	QDir().mkpath(QFileInfo(targetPath).absolutePath());
	QFile out(targetPath);
	if (!out.open(QIODevice::WriteOnly)) {
		return false;
	}
	out.write(writer.result());
	out.close();

	Window::Theme::ApplyDefaultWithPath(targetPath);
	Window::Theme::KeepApplied();
	return true;
}

void StartEnd4Watcher() {
	if (_end4Watcher) {
		return;
	}
	const auto path = End4ColorsJsonPath();
	if (!QFileInfo::exists(path)) {
		return;
	}
	_end4Watcher = std::make_unique<QFileSystemWatcher>();
	_end4Watcher->addPath(path);

	static auto debounceTimer = new QTimer();
	debounceTimer->setSingleShot(true);
	debounceTimer->setInterval(250);
	QObject::connect(debounceTimer, &QTimer::timeout, [] {
		GenerateAndApplyEnd4Theme();
	});

	QObject::connect(
		_end4Watcher.get(),
		&QFileSystemWatcher::fileChanged,
		[](const QString &path) {
			if (_end4Watcher && !path.isEmpty()) {
				_end4Watcher->addPath(path);
			}
			debounceTimer->start();
		});
}

void CheckEnd4SyncStartup() {
	if (End4SyncEnabled() && End4Available()) {
		StartEnd4Watcher();
		GenerateAndApplyEnd4Theme();
	}
}

} // namespace Novagram
