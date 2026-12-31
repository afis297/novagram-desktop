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
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <memory>
#include <set>

namespace Novagram {
namespace {

QPointer<QFileSystemWatcher> _end4Watcher;
QPointer<QTimer> _end4DebounceTimer;
QPointer<QFileSystemWatcher> _noctaliaWatcher;
QPointer<QTimer> _noctaliaDebounceTimer;

QString End4EnabledConfigPath() {
	return cWorkingDir() + u"tdata/novagram_end4.enabled"_q;
}

QString NoctaliaEnabledConfigPath() {
	return cWorkingDir() + u"tdata/novagram_noctalia.enabled"_q;
}

QString ConfigHome() {
	const auto configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
	return !configHome.isEmpty()
		? configHome
		: (QDir::homePath() + u"/.config"_q);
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

QString NoctaliaColorsCssPath() {
	const auto baseConfig = ConfigHome();
	const auto gtk4 = baseConfig + u"/gtk-4.0/colors.css"_q;
	if (QFileInfo::exists(gtk4)) {
		return gtk4;
	}
	return baseConfig + u"/gtk-3.0/colors.css"_q;
}

QString NoctaliaKittyThemePath() {
	return ConfigHome() + u"/kitty/themes/noctalia.conf"_q;
}

QString NoctaliaBtopThemePath() {
	return ConfigHome() + u"/btop/themes/noctalia.theme"_q;
}

QString NoctaliaStateSettingsPath() {
	const auto stateHome = qEnvironmentVariable("XDG_STATE_HOME");
	const auto baseState = !stateHome.isEmpty()
		? stateHome
		: (QDir::homePath() + u"/.local/state"_q);
	return baseState + u"/noctalia/settings.toml"_q;
}

QString NoctaliaThemePath() {
	return cWorkingDir() + u"tdata/noctalia.tdesktop-theme"_q;
}

bool NoctaliaAvailable() {
	return QFileInfo::exists(NoctaliaKittyThemePath())
		|| QFileInfo::exists(NoctaliaBtopThemePath())
		|| QFileInfo::exists(NoctaliaColorsCssPath());
}

bool NoctaliaSyncApplied() {
	return Window::Theme::Background()->themeObject().pathAbsolute
		== NoctaliaThemePath();
}

bool NoctaliaSyncEnabled() {
	return QFile::exists(NoctaliaEnabledConfigPath());
}

QJsonObject LoadNoctaliaCssAsM3(const QString &cssPath) {
	QFile f(cssPath);
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto text = QString::fromUtf8(f.readAll());
	QHash<QString, QString> css;
	const QRegularExpression re(u"@define-color\\s+([A-Za-z0-9_]+)\\s+(#[0-9a-fA-F]{6,8})\\s*;"_q);
	auto it = re.globalMatch(text);
	while (it.hasNext()) {
		const auto m = it.next();
		css.insert(m.captured(1), m.captured(2));
	}
	if (css.isEmpty()) {
		return {};
	}
	const auto pick = [&](std::initializer_list<const char*> keys, const QString &fallback) {
		for (const auto *k : keys) {
			const auto v = css.value(QString::fromLatin1(k));
			if (!v.isEmpty()) {
				return v;
			}
		}
		return fallback;
	};
	QJsonObject m3;
	const auto bg = pick({ "theme_base_color_breeze", "content_view_bg_breeze", "window_bg_color" }, u"#111112"_q);
	const auto surface = pick({ "theme_bg_color_breeze", "theme_header_background_breeze", "window_bg_color" }, bg);
	const auto sc = pick({ "theme_button_background_normal_breeze", "theme_header_background_light_breeze" }, surface);
	const auto sch = pick({ "theme_unfocused_selected_bg_color_breeze", "theme_view_active_decoration_color_breeze" }, sc);
	const auto schigh = pick({ "borders_breeze", "tooltip_border_breeze" }, sch);
	const auto primary = pick({ "link_color_breeze", "theme_selected_bg_color_breeze", "accent_bg_color" }, u"#8fc9fc"_q);
	const auto onPrimary = pick({ "theme_selected_fg_color_breeze", "theme_button_foreground_active_breeze" }, u"#2a313c"_q);
	const auto onSurface = pick({ "theme_text_color_breeze", "theme_fg_color_breeze", "window_fg_color" }, u"#e4e2e3"_q);
	const auto onSurfaceVar = pick({ "insensitive_fg_color_breeze", "insensitive_base_fg_color_breeze" }, u"#848486"_q);
	m3.insert(u"background"_q, bg);
	m3.insert(u"surface"_q, surface);
	m3.insert(u"surface_container_lowest"_q, bg);
	m3.insert(u"surface_container"_q, sc);
	m3.insert(u"surface_container_high"_q, sch);
	m3.insert(u"surface_container_highest"_q, schigh);
	m3.insert(u"primary"_q, primary);
	m3.insert(u"primary_container"_q, sch);
	m3.insert(u"on_primary"_q, onPrimary);
	m3.insert(u"secondary"_q, pick({ "theme_selected_bg_color_breeze" }, primary));
	m3.insert(u"secondary_container"_q, sch);
	m3.insert(u"tertiary"_q, pick({ "link_visited_color_breeze" }, primary));
	m3.insert(u"on_surface"_q, onSurface);
	m3.insert(u"on_surface_variant"_q, onSurfaceVar);
	m3.insert(u"outline"_q, pick({ "borders_breeze" }, schigh));
	m3.insert(u"error"_q, pick({ "error_color_breeze" }, u"#ffb3b4"_q));
	return m3;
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
	if (enabled && NoctaliaSyncEnabled()) {
		SetNoctaliaSyncEnabled(false);
	}
	const auto path = End4EnabledConfigPath();
	if (enabled) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QSaveFile f(path);
		if (f.open(QIODevice::WriteOnly)) {
			f.write("1\n");
			f.commit();
		}
		StartEnd4Watcher();
	} else {
		QFile::remove(path);
		if (_end4DebounceTimer) {
			_end4DebounceTimer->stop();
		}
		if (_end4Watcher) {
			_end4Watcher->deleteLater();
			_end4Watcher = nullptr;
		}
	}
}

void SetNoctaliaSyncEnabled(bool enabled) {
	if (enabled && End4SyncEnabled()) {
		SetEnd4SyncEnabled(false);
	}
	const auto path = NoctaliaEnabledConfigPath();
	if (enabled) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QSaveFile f(path);
		if (f.open(QIODevice::WriteOnly)) {
			f.write("1\n");
			f.commit();
		}
		StartNoctaliaWatcher();
	} else {
		QFile::remove(path);
		if (_noctaliaDebounceTimer) {
			_noctaliaDebounceTimer->stop();
		}
		if (_noctaliaWatcher) {
			_noctaliaWatcher->deleteLater();
			_noctaliaWatcher = nullptr;
		}
	}
}

namespace {

bool WriteAndApplyThemeArchive(
		const QString &targetPath,
		const QColor &bgColor,
		const QByteArray &newColors) {
	QImage bgImage(16, 16, QImage::Format_ARGB32);
	bgImage.fill(bgColor);
	QByteArray bgData;
	{
		QBuffer buf(&bgData);
		buf.open(QIODevice::WriteOnly);
		if (!bgImage.save(&buf, "JPG", 100)) {
			return false;
		}
	}
	if (bgData.isEmpty() || newColors.isEmpty()) {
		return false;
	}

	zlib::FileToWrite writer;
	zip_fileinfo zfi = { { 0, 0, 0, 0, 0, 0 }, 0, 0, 0 };
	if (writer.openNewFile("background.jpg", &zfi, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION) != ZIP_OK) {
		return false;
	}
	writer.writeInFile(bgData.constData(), bgData.size());
	writer.closeFile();
	if (writer.openNewFile("colors.tdesktop-theme", &zfi, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION) != ZIP_OK) {
		return false;
	}
	writer.writeInFile(newColors.constData(), newColors.size());
	writer.closeFile();
	writer.close();
	if (writer.error() != ZIP_OK) {
		return false;
	}

	QDir().mkpath(QFileInfo(targetPath).absolutePath());
	QSaveFile out(targetPath);
	if (!out.open(QIODevice::WriteOnly)) {
		return false;
	}
	out.write(writer.result());
	if (!out.commit()) {
		return false;
	}
	Window::Theme::ApplyDefaultWithPath(targetPath);
	Window::Theme::KeepApplied();
	return true;
}

struct ThemeSpec {
	QString bg;
	QString surface;
	QString panel;
	QString inBubble;
	QString outBubble;
	QString accent;
	QString fg;
	QString sub;
};

bool ApplyBuiltTheme(
		const QString &targetPath,
		const ThemeSpec &s,
		bool isGold,
		bool stripBlueGrays,
		bool preserveChatColors,
		const QString &marker) {
	const auto mixColor = [](const QColor &a, const QColor &b, double t) {
		const auto mix = [t](int x, int y) {
			return int(x * (1. - t) + y * t + 0.5);
		};
		return QColor(
			mix(a.red(), b.red()),
			mix(a.green(), b.green()),
			mix(a.blue(), b.blue()));
	};
	const QColor cBg(s.bg);
	const QColor cSurf(s.surface);
	const QColor cPanel(s.panel);
	const QColor cIn(s.inBubble);
	const QColor cOut(s.outBubble);
	const QColor cAccent(s.accent);
	const QColor cFg(s.fg);
	const QColor cSub(s.sub);
	const auto hexStr = [](const QColor &c, const QString &alphaSuffix) {
		return u"#%1%2%3"_q
			.arg(c.red(), 2, 16, QChar('0'))
			.arg(c.green(), 2, 16, QChar('0'))
			.arg(c.blue(), 2, 16, QChar('0'))
			+ alphaSuffix;
	};
	const auto hex = [&](const QColor &c) {
		return hexStr(c, QString());
	};
	const auto accentOver = hex(cAccent.lighter(112));
	const auto accentRipple = hex(cAccent.lighter(125));
	const auto accentLight = hex(mixColor(cAccent, QColor(255, 255, 255), 0.35));
	const auto accentDeep = hex(mixColor(cAccent, QColor(0, 0, 0), 0.42));
	const auto accentDeepOver = hex(mixColor(cAccent, QColor(0, 0, 0), 0.30));
	const auto accentDeepest = hex(mixColor(cAccent, QColor(0, 0, 0), 0.58));
	const auto selectedIn = hex(mixColor(cIn, cAccent, 0.16));
	const auto selectedOut = hex(mixColor(cOut, cAccent, 0.16));
	const auto separator = hex(mixColor(cPanel, cSub, 0.22));
	const auto disabledFg = hex(mixColor(cSub, cPanel, 0.55));
	const auto callBarMuted = hex(mixColor(cAccent, cBg, 0.78));
	const auto waveformInactiveIn = hex(mixColor(cIn, cSub, 0.35));
	const auto waveformInactiveOut = hex(mixColor(cOut, cSub, 0.42));
	const auto waveformInactiveInSelected = hex(mixColor(mixColor(cIn, cAccent, 0.16), cSub, 0.35));
	const auto waveformInactiveOutSelected = hex(mixColor(mixColor(cOut, cAccent, 0.16), cSub, 0.42));
	const QString activeRowBg = preserveChatColors
		? u"#2b5278"_q
		: (isGold ? u"#2e2409"_q : s.inBubble);
	const QString mutedBadgeBg = preserveChatColors
		? u"#3f5a78"_q
		: (isGold ? u"#3d300c"_q : hex(mixColor(cIn, cSub, 0.22)));
	const QString mutedBadgeFg = isGold ? u"#fff8dc"_q : s.fg;
	const std::map<QString, QString> overrides = {
		{ u"windowBg"_q, s.surface },
		{ u"windowFg"_q, s.fg },
		{ u"windowSubTextFg"_q, s.sub },
		{ u"windowSubTextFgOver"_q, s.fg },
		{ u"windowFgOver"_q, s.fg },
		{ u"windowBoldFg"_q, s.fg },
		{ u"windowBoldFgOver"_q, s.fg },
		{ u"windowActiveTextFg"_q, s.accent },
		{ u"windowBgOver"_q, s.panel },
		{ u"windowBgRipple"_q, s.inBubble },
		{ u"windowFgActive"_q, s.fg },
		{ u"windowBgActive"_q, s.accent },
		{ u"titleBg"_q, s.bg },
		{ u"titleBgActive"_q, s.bg },
		{ u"titleShadow"_q, s.bg },
		{ u"titleFg"_q, s.sub },
		{ u"titleFgActive"_q, isGold ? s.accent : s.fg },
		{ u"titleButtonBgOver"_q, s.panel },
		{ u"titleButtonBgActive"_q, s.surface },
		{ u"titleButtonBgActiveOver"_q, s.panel },
		{ u"titleButtonFgOver"_q, s.fg },
		{ u"boxBg"_q, s.surface },
		{ u"boxSearchBg"_q, s.panel },
		{ u"boxTitleFg"_q, s.fg },
		{ u"menuBg"_q, s.panel },
		{ u"menuBgOver"_q, s.inBubble },
		{ u"menuBgRipple"_q, s.inBubble },
		{ u"menuIconFgOver"_q, s.fg },
		{ u"menuFgDisabled"_q, disabledFg },
		{ u"menuSeparatorFg"_q, separator },
		{ u"inputBorderFg"_q, separator },
		{ u"filterInputBorderFg"_q, separator },
		{ u"filterInputInactiveBg"_q, s.panel },
		{ u"filterInputActiveBg"_q, s.inBubble },
		{ u"searchedBarBg"_q, s.panel },
		{ u"searchedBarFg"_q, s.sub },
		{ u"tooltipBg"_q, s.panel },
		{ u"tooltipFg"_q, s.fg },
		{ u"tooltipBorderFg"_q, separator },
		{ u"toastBg"_q, s.panel },
		{ u"lightButtonBg"_q, s.surface },
		{ u"lightButtonBgOver"_q, s.panel },
		{ u"lightButtonBgRipple"_q, s.inBubble },
		{ u"outlineButtonBgOver"_q, s.panel },
		{ u"outlineButtonBgRipple"_q, s.inBubble },
		{ u"activeButtonBg"_q, s.accent },
		{ u"activeButtonBgOver"_q, accentOver },
		{ u"activeButtonBgRipple"_q, accentRipple },
		{ u"activeButtonFg"_q, s.bg },
		{ u"activeButtonFgOver"_q, s.bg },
		{ u"activeButtonSecondaryFg"_q, s.bg },
		{ u"activeButtonSecondaryFgOver"_q, s.bg },
		{ u"contactsBg"_q, s.surface },
		{ u"contactsBgOver"_q, s.panel },
		{ u"contactsStatusFg"_q, s.sub },
		{ u"contactsStatusFgOver"_q, s.sub },
		{ u"contactsStatusFgOnline"_q, s.accent },
		{ u"introTitleFg"_q, s.fg },
		{ u"introDescriptionFg"_q, s.sub },
		{ u"dialogsBg"_q, s.surface },
		{ u"dialogsBgOver"_q, s.panel },
		{ u"dialogsBgActive"_q, activeRowBg },
		{ u"dialogsRippleBg"_q, s.panel },
		{ u"dialogsRippleBgActive"_q, s.outBubble },
		{ u"dialogsNameFg"_q, isGold ? u"#ffe999"_q : s.fg },
		{ u"dialogsNameFgOver"_q, s.fg },
		{ u"dialogsNameFgActive"_q, s.accent },
		{ u"dialogsChatIconFg"_q, isGold ? s.accent : s.sub },
		{ u"dialogsTextFg"_q, s.sub },
		{ u"dialogsDateFg"_q, s.sub },
		{ u"dialogsUnreadBg"_q, s.accent },
		{ u"dialogsUnreadFg"_q, s.bg },
		{ u"dialogsUnreadBgOver"_q, s.accent },
		{ u"dialogsUnreadFgOver"_q, s.bg },
		{ u"dialogsUnreadBgActive"_q, s.accent },
		{ u"dialogsUnreadFgActive"_q, s.bg },
		{ u"dialogsUnreadBgMuted"_q, mutedBadgeBg },
		{ u"dialogsUnreadFgMuted"_q, mutedBadgeFg },
		{ u"dialogsUnreadBgMutedOver"_q, mutedBadgeBg },
		{ u"dialogsUnreadFgMutedOver"_q, mutedBadgeFg },
		{ u"dialogsUnreadBgMutedActive"_q, mutedBadgeBg },
		{ u"dialogsUnreadFgMutedActive"_q, mutedBadgeFg },
		{ u"dialogsVerifiedIconBg"_q, s.accent },
		{ u"dialogsVerifiedIconFg"_q, s.bg },
		{ u"dialogsOnlineBadgeFg"_q, s.accent },
		{ u"historyPeerSavedMessagesBg"_q, accentDeep },
		{ u"historyPeerSavedMessagesBg2"_q, accentDeepest },
		{ u"historyUnreadBarBg"_q, s.inBubble },
		{ u"historyUnreadBarFg"_q, s.fg },
		{ u"historyTextOutFg"_q, s.fg },
		{ u"historyTextOutFgSelected"_q, s.fg },
		{ u"historyLinkInFg"_q, s.accent },
		{ u"historyLinkInFgSelected"_q, accentLight },
		{ u"historyLinkOutFg"_q, s.accent },
		{ u"historyLinkOutFgSelected"_q, accentLight },
		{ u"historyOutIconFg"_q, isGold ? u"#ffe57f"_q : s.accent },
		{ u"historyOutIconFgSelected"_q, isGold ? u"#ffe57f"_q : accentLight },
		{ u"historySendingOutIconFg"_q, isGold ? u"#ffe57f"_q : s.accent },
		{ u"msgInBg"_q, s.inBubble },
		{ u"msgInBgSelected"_q, isGold ? activeRowBg : selectedIn },
		{ u"msgOutBg"_q, s.outBubble },
		{ u"msgOutBgSelected"_q, isGold ? u"#6b5309"_q : selectedOut },
		{ u"msgServiceBg"_q, s.panel + u"d0"_q },
		{ u"msgServiceBgSelected"_q, accentDeep },
		{ u"msgInMonoFg"_q, s.accent },
		{ u"msgInMonoFgSelected"_q, accentLight },
		{ u"msgOutMonoFg"_q, s.accent },
		{ u"msgOutMonoFgSelected"_q, accentLight },
		{ u"msgFileInBg"_q, accentDeep },
		{ u"msgFileInBgOver"_q, accentDeepOver },
		{ u"msgFileInBgSelected"_q, accentDeep },
		{ u"msgFileOutBg"_q, accentDeep },
		{ u"msgFileOutBgOver"_q, accentDeepOver },
		{ u"msgFileOutBgSelected"_q, accentDeep },
		{ u"msgFile1Bg"_q, accentDeep },
		{ u"msgFile1BgDark"_q, s.outBubble },
		{ u"msgFile1BgOver"_q, accentDeepOver },
		{ u"msgFile1BgSelected"_q, accentDeep },
		{ u"msgWaveformInInactive"_q, waveformInactiveIn },
		{ u"msgWaveformInInactiveSelected"_q, waveformInactiveInSelected },
		{ u"msgWaveformOutInactive"_q, waveformInactiveOut },
		{ u"msgWaveformOutInactiveSelected"_q, waveformInactiveOutSelected },
		{ u"profileVerifiedCheckBg"_q, s.accent },
		{ u"profileVerifiedCheckFg"_q, s.bg },
		{ u"historyComposeAreaBg"_q, s.panel },
		{ u"historyComposeButtonBg"_q, s.panel },
		{ u"historyComposeButtonBgOver"_q, s.inBubble },
		{ u"historyComposeButtonBgRipple"_q, s.inBubble },
		{ u"historySendIconFg"_q, s.accent },
		{ u"historySendIconFgOver"_q, accentOver },
		{ u"historyToDownBg"_q, s.panel },
		{ u"historyToDownBgOver"_q, s.inBubble },
		{ u"emojiPanBg"_q, s.surface },
		{ u"emojiPanHeaderBg"_q, s.panel },
		{ u"mainMenuBg"_q, s.surface },
		{ u"mainMenuCoverBg"_q, isGold ? u"#292008"_q : s.bg },
		{ u"mainMenuCloudBg"_q, s.accent },
		{ u"mainMenuCloudFg"_q, s.bg },
		{ u"topBarBg"_q, s.panel },
		{ u"sideBarBg"_q, s.bg },
		{ u"sideBarBgActive"_q, isGold ? u"#2b2208"_q : s.panel },
		{ u"sideBarBgRipple"_q, s.inBubble },
		{ u"sideBarTextFg"_q, s.fg },
		{ u"sideBarTextFgActive"_q, s.fg },
		{ u"sideBarIconFg"_q, s.sub },
		{ u"sideBarIconFgActive"_q, s.accent },
		{ u"sideBarBadgeBg"_q, s.accent },
		{ u"sideBarBadgeFg"_q, s.bg },
		{ u"sideBarBadgeBgMuted"_q, mutedBadgeBg },
		{ u"callAnswerBg"_q, accentDeep },
		{ u"callAnswerRipple"_q, accentDeepOver },
		{ u"callAnswerBgOuter"_q, s.accent + u"26"_q },
		{ u"callCancelBg"_q, s.panel },
		{ u"callCancelFg"_q, s.fg },
		{ u"callCancelRipple"_q, s.inBubble },
		{ u"callBarBg"_q, accentDeep },
		{ u"callBarBgMuted"_q, callBarMuted },
		{ u"callBarFg"_q, s.fg },
		{ u"callBarMuteRipple"_q, s.accent + u"33"_q },
		{ u"callBarUnmuteRipple"_q, s.accent + u"33"_q },
		{ u"groupCallLive1"_q, s.accent },
		{ u"groupCallLive2"_q, accentLight },
		{ u"groupCallMuted1"_q, accentDeepOver },
		{ u"groupCallMuted2"_q, accentDeep },
	};
	QFile baseThemeFile(u":/gui/night.tdesktop-theme"_q);
	if (!baseThemeFile.open(QIODevice::ReadOnly)) return false;
	const auto baseBytes = baseThemeFile.readAll();
	baseThemeFile.close();
	zlib::FileToRead reader(baseBytes);
	const auto colorsData = reader.readFileContent("colors.tdesktop-theme", 0, 1024 * 1024);
	reader.close();
	if (colorsData.isEmpty()) return false;

	const auto preserveChatKey = [&](const QString &key) -> bool {
		if (!preserveChatColors) {
			return false;
		}
		return key == u"msgInBg"_q
			|| key == u"msgInBgSelected"_q
			|| key == u"msgOutBg"_q
			|| key == u"msgOutBgSelected"_q
			|| key.startsWith(u"msgFileInBg"_q)
			|| key.startsWith(u"msgFileOutBg"_q)
			|| key.startsWith(u"msgFile1Bg"_q);
	};
	const auto remapBlueHex = [&](const QString &key, const QString &hex) -> QString {
		const bool isIndexedPeerColor = key.startsWith(u"historyPeer"_q)
			&& key.size() > 11
			&& key[11].isDigit();
		if (isIndexedPeerColor || key.startsWith(u"msgFile2"_q)
			|| key.startsWith(u"msgFile3"_q) || key.startsWith(u"msgFile4"_q)) {
			return hex;
		}
		const auto alpha = (hex.size() == 9) ? hex.mid(7, 2) : QString();
		const QColor orig(hex.left(7));
		const int r = orig.red(), g = orig.green(), b = orig.blue();
		if (b <= r + (stripBlueGrays ? 3 : 6) || b < g) {
			return hex;
		}
		const int sat = b - std::min(r, g);
		const double lum = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0;
		if (sat > 50) {
			if (lum < 0.36) {
				return hexStr(cOut, alpha);
			}
			return hexStr(cAccent, alpha);
		}
		if (lum < 0.12) return hexStr(cBg, alpha);
		if (lum < 0.19) return hexStr(cSurf, alpha);
		if (lum < 0.25) return hexStr(cPanel, alpha);
		if (lum < 0.34) return hexStr(cIn, alpha);
		return hexStr(cSub, alpha);
	};
	static const auto re = QRegularExpression(u"^(\\s*)([A-Za-z0-9_]+)(\\s*:\\s*)([^;]+)(;.*)$"_q);
	static const auto hexRe = QRegularExpression(u"#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?"_q);
	QStringList outLines;
	std::set<QString> seenKeys;
	for (auto line : QString::fromUtf8(colorsData).split('\n')) {
		const auto m = re.match(line);
		if (m.hasMatch()) {
			const auto key = m.captured(2);
			seenKeys.insert(key);
			if (preserveChatKey(key)) {
				outLines.append(line);
				continue;
			}
			const auto it = overrides.find(key);
			if (it != overrides.end()) {
				outLines.append(m.captured(1) + key + u": "_q + it->second + m.captured(5));
				continue;
			}
			auto val = m.captured(4);
			auto hm = hexRe.globalMatch(val);
			QString rebuilt;
			int lastPos = 0;
			while (hm.hasNext()) {
				const auto match = hm.next();
				rebuilt += val.mid(lastPos, match.capturedStart() - lastPos);
				rebuilt += remapBlueHex(key, match.captured(0));
				lastPos = match.capturedEnd();
			}
			rebuilt += val.mid(lastPos);
			outLines.append(m.captured(1) + key + m.captured(3) + rebuilt + m.captured(5));
			continue;
		}
		outLines.append(line);
	}
	for (const auto &[key, val] : overrides) {
		if (!seenKeys.contains(key) && !preserveChatKey(key)) {
			outLines.append(key + u": "_q + val + u";"_q);
		}
	}
	outLines.prepend(marker);
	const auto newColors = outLines.join('\n').toUtf8();
	return WriteAndApplyThemeArchive(targetPath, cBg, newColors);
}

bool GeneratePaletteTheme(
		const QString &targetPath,
		QColor bg,
		QColor accent,
		QColor fg,
		QColor sub) {
	for (auto *c : { &bg, &accent, &fg, &sub }) {
		if (c->alpha() != 255) {
			c->setAlpha(255);
		}
	}
	const auto light = (bg.lightnessF() > 0.58f);
	if (!fg.isValid()) {
		fg = light ? QColor(u"#1a1c20"_q) : QColor(u"#e6eaf2"_q);
	}
	if (!accent.isValid()) {
		accent = QColor(u"#7fc8ff"_q);
	}
	if (!sub.isValid()) {
		sub = light ? QColor(u"#5f6470"_q) : QColor(u"#8b94a7"_q);
	}
	const auto mix = [](const QColor &a, const QColor &b, double t) {
		const auto part = [t](int x, int y) {
			return int(x * (1. - t) + y * t + 0.5);
		};
		return QColor(
			part(a.red(), b.red()),
			part(a.green(), b.green()),
			part(a.blue(), b.blue()));
	};
	const auto hex = [](const QColor &c) {
		return u"#%1%2%3"_q
			.arg(c.red(), 2, 16, QChar('0'))
			.arg(c.green(), 2, 16, QChar('0'))
			.arg(c.blue(), 2, 16, QChar('0'));
	};
	const auto spec = ThemeSpec{
		.bg = hex(bg),
		.surface = hex(bg),
		.panel = hex(mix(bg, accent, light ? 0.08 : 0.075)),
		.inBubble = hex(mix(bg, accent, light ? 0.18 : 0.14)),
		.outBubble = hex(mix(bg, accent, light ? 0.36 : 0.32)),
		.accent = hex(accent),
		.fg = hex(fg),
		.sub = hex(sub),
	};
	return ApplyBuiltTheme(
		targetPath,
		spec,
		false,
		true,
		false,
		u"// novagram-theme-v7"_q);
}

bool ReadNoctaliaKittyPalette(
		QColor &bg,
		QColor &fg,
		QColor &accent,
		QColor &sub) {
	QFile f(NoctaliaKittyThemePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto text = QString::fromUtf8(f.readAll());
	const auto get = [&](const QString &key) {
		const auto re = QRegularExpression(
			u"(?m)^\\s*"_q + key + u"\\s+(#[0-9a-fA-F]{6,8})"_q);
		const auto m = re.match(text);
		return (m.hasMatch() && QColor(m.captured(1)).isValid())
			? QColor(m.captured(1))
			: QColor();
	};
	bg = get(u"background"_q);
	if (!bg.isValid()) {
		return false;
	}
	fg = get(u"foreground"_q);
	accent = get(u"active_border_color"_q);
	if (!accent.isValid()) accent = get(u"url_color"_q);
	if (!accent.isValid()) accent = get(u"color4"_q);
	if (!accent.isValid()) accent = get(u"color2"_q);
	sub = get(u"color8"_q);
	if (!sub.isValid()) sub = get(u"color7"_q);
	return true;
}

bool ReadNoctaliaBtopPalette(
		QColor &bg,
		QColor &fg,
		QColor &accent,
		QColor &sub) {
	QFile f(NoctaliaBtopThemePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto text = QString::fromUtf8(f.readAll());
	const auto get = [&](const QString &key) {
		const auto re = QRegularExpression(
			u"theme\\["_q + key + u"\\]=\\\"(#[0-9a-fA-F]{6,8})\\\""_q);
		const auto m = re.match(text);
		return (m.hasMatch() && QColor(m.captured(1)).isValid())
			? QColor(m.captured(1))
			: QColor();
	};
	bg = get(u"main_bg"_q);
	if (!bg.isValid()) {
		return false;
	}
	fg = get(u"main_fg"_q);
	accent = get(u"title"_q);
	if (!accent.isValid()) accent = get(u"hi_fg"_q);
	sub = get(u"inactive_fg"_q);
	return true;
}

bool ReadNoctaliaLivePalette(
		QColor &bg,
		QColor &fg,
		QColor &accent,
		QColor &sub) {
	return ReadNoctaliaKittyPalette(bg, fg, accent, sub)
		|| ReadNoctaliaBtopPalette(bg, fg, accent, sub);
}

bool GenerateM3Theme(const QJsonObject &m3, const QString &targetPath) {
	const auto colorOr = [&](const char *key, const QString &fallback) {
		const auto val = m3.value(key).toString();
		auto c = QColor(val);
		return c.isValid() ? c : QColor(fallback);
	};
	const auto vivid = [](const QColor &c) {
		return c.isValid()
			&& c.hsvSaturationF() >= 0.28f
			&& c.valueF() >= 0.55f;
	};
	auto accent = colorOr("primary", u"#7c5cff"_q);
	if (!vivid(accent)) {
		static const auto keys = {
			"tertiary", "secondary", "tertiary_fixed", "primary_fixed" };
		for (const auto *key : keys) {
			const auto candidate = QColor(m3.value(key).toString());
			if (vivid(candidate)) {
				accent = candidate;
				break;
			}
		}
	}
	if (!vivid(accent)) {
		accent = QColor::fromHsvF(0.66, 0.55, 0.92);
	}
	if (accent.valueF() < 0.72f) {
		const auto hue = (accent.hsvHueF() >= 0.) ? accent.hsvHueF() : 0.66f;
		const auto sat = std::clamp(accent.hsvSaturationF(), 0.35f, 0.85f);
		accent = QColor::fromHsvF(hue, sat, 0.82f);
	}
	const auto mix = [](const QColor &a, const QColor &b, double t) {
		const auto part = [t](int x, int y) {
			return int(x * (1. - t) + y * t + 0.5);
		};
		return QColor(
			part(a.red(), b.red()),
			part(a.green(), b.green()),
			part(a.blue(), b.blue()));
	};
	const auto hex = [](const QColor &c) {
		return u"#%1%2%3"_q
			.arg(c.red(), 2, 16, QChar('0'))
			.arg(c.green(), 2, 16, QChar('0'))
			.arg(c.blue(), 2, 16, QChar('0'));
	};
	const auto cBg = QColor(u"#0b0e14"_q);
	const auto cPanel = mix(cBg, accent, 0.075);
	const auto cIn = mix(cBg, accent, 0.14);
	const auto cOut = mix(cBg, accent, 0.32);
	const auto spec = ThemeSpec{
		.bg = hex(cBg),
		.surface = hex(cBg),
		.panel = hex(cPanel),
		.inBubble = hex(cIn),
		.outBubble = hex(cOut),
		.accent = hex(accent),
		.fg = u"#e6eaf2"_q,
		.sub = u"#8b94a7"_q,
	};
	return ApplyBuiltTheme(
		targetPath,
		spec,
		false,
		true,
		false,
		u"// novagram-theme-v7"_q);
}

} // namespace

bool GenerateAndApplyNoctaliaTheme() {
	QColor bg, fg, accent, sub;
	if (ReadNoctaliaLivePalette(bg, fg, accent, sub)) {
		return GeneratePaletteTheme(
			NoctaliaThemePath(),
			bg,
			accent,
			fg,
			sub);
	}
	const auto m3 = LoadNoctaliaCssAsM3(NoctaliaColorsCssPath());
	if (m3.isEmpty()) {
		return false;
	}
	return GenerateM3Theme(m3, NoctaliaThemePath());
}

bool GenerateAndApplyEnd4Theme() {
	QFile jsonFile(End4ColorsJsonPath());
	if (!jsonFile.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto doc = QJsonDocument::fromJson(jsonFile.readAll());
	jsonFile.close();
	if (!doc.isObject()) {
		return false;
	}
	const auto m3 = doc.object();
	if (m3.isEmpty()) {
		return false;
	}
	return GenerateM3Theme(m3, End4ThemePath());
}


namespace {

double RelativeLuminance(const QColor &c) {
	auto channel = [](double v) {
		return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * channel(c.redF())
		+ 0.7152 * channel(c.greenF())
		+ 0.0722 * channel(c.blueF());
}

double ContrastRatio(const QColor &a, const QColor &b) {
	const auto la = RelativeLuminance(a);
	const auto lb = RelativeLuminance(b);
	const auto hi = std::max(la, lb);
	const auto lo = std::min(la, lb);
	return (hi + 0.05) / (lo + 0.05);
}

int ColorDistance(const QColor &a, const QColor &b) {
	const auto dr = a.red() - b.red();
	const auto dg = a.green() - b.green();
	const auto db = a.blue() - b.blue();
	return int(std::sqrt(dr * dr + dg * dg + db * db));
}

} // namespace

QColor RecentOnlineDotColor(const QColor &onlineColor, const QColor &background) {
	const auto hasBackground = background.isValid() && background.alpha() > 0;
	const auto darkBackground = !hasBackground
		|| RelativeLuminance(background) < 0.35;
	auto hue = 0;
	auto saturation = 0;
	auto value = 0;
	const auto hasOnline = onlineColor.isValid();
	if (hasOnline) {
		onlineColor.getHsv(&hue, &saturation, &value);
		if (hue < 0) {
			hue = 0;
		}
	} else {
		hue = 0;
		saturation = 0;
		value = 0;
	}
	const auto shiftedHue = (hue + 150) % 360;
	auto candidate = QColor::fromHsvF(
		shiftedHue / 360.0,
		std::clamp(saturation / 255.0, 0.55, 1.0),
		std::clamp(value / 255.0, 0.85, 1.0));

	const auto fallback = darkBackground
		? QColor(0x40, 0xC4, 0xFF)
		: QColor(0x0D, 0x47, 0xA1);
	const auto secondary = darkBackground
		? QColor(0xFF, 0x8A, 0x65)
		: QColor(0x8E, 0x24, 0xAA);

	const auto usable = [&](const QColor &color) {
		if (!color.isValid()) {
			return false;
		} else if (hasBackground
			&& ContrastRatio(color, background) < 2.5) {
			return false;
		} else if (onlineColor.isValid()
			&& ColorDistance(color, onlineColor) < 110) {
			return false;
		}
		return true;
	};
	for (const auto &choice : { candidate, fallback, secondary }) {
		if (usable(choice)) {
			return choice;
		}
	}
	return darkBackground ? QColor(Qt::white) : QColor(Qt::black);
}

bool ApplyForkTheme(const QString &id) {
	if (End4SyncEnabled()) {
		SetEnd4SyncEnabled(false);
	}
	if (NoctaliaSyncEnabled()) {
		SetNoctaliaSyncEnabled(false);
	}
	ThemeSpec s;
	if (id == u"amoled"_q) {
		s = { u"#000000"_q, u"#000000"_q, u"#09090a"_q, u"#141416"_q, u"#222226"_q, u"#f4f4f5"_q, u"#f5f5f5"_q, u"#8e8e93"_q };
	} else if (id == u"black"_q) {
		s = { u"#09090a"_q, u"#101012"_q, u"#17171a"_q, u"#1e1e22"_q, u"#2a2a30"_q, u"#e4e4e7"_q, u"#f4f4f5"_q, u"#94949c"_q };
	} else if (id == u"novaneon"_q) {
		s = { u"#090b12"_q, u"#0d0f1a"_q, u"#141728"_q, u"#1a1e33"_q, u"#1a3b5c"_q, u"#00e5ff"_q, u"#e8f1ff"_q, u"#8ea4c8"_q };
	} else if (id == u"catppuccin"_q) {
		s = { u"#11111b"_q, u"#1e1e2e"_q, u"#181825"_q, u"#313244"_q, u"#3e3557"_q, u"#cba6f7"_q, u"#cdd6f4"_q, u"#a6adc8"_q };
	} else if (id == u"dracula"_q) {
		s = { u"#191a21"_q, u"#282a36"_q, u"#21222c"_q, u"#343746"_q, u"#443c68"_q, u"#bd93f9"_q, u"#f8f8f2"_q, u"#6272a4"_q };
	} else if (id == u"novagold"_q) {
		s = { u"#0d0c08"_q, u"#14120b"_q, u"#1c190f"_q, u"#26200e"_q, u"#594507"_q, u"#f9c80e"_q, u"#fff8dc"_q, u"#cbb878"_q };
	} else if (id == u"novagold_amoled"_q) {
		s = { u"#000000"_q, u"#000000"_q, u"#0d0b05"_q, u"#1c1708"_q, u"#544006"_q, u"#f9c80e"_q, u"#fff8dc"_q, u"#cbb878"_q };
	} else if (id == u"novaamber_soft"_q) {
		s = { u"#0e0e10"_q, u"#151517"_q, u"#1c1c1e"_q, u"#211f19"_q, u"#3a3015"_q, u"#d4a72c"_q, u"#f0eee8"_q, u"#a39a80"_q };
	} else if (id == u"novaamber_amoled"_q) {
		s = { u"#000000"_q, u"#000000"_q, u"#080809"_q, u"#151410"_q, u"#332910"_q, u"#d4a72c"_q, u"#f0eee8"_q, u"#a39a80"_q };
	} else {
		return false;
	}
	const bool isGold = (id == u"novagold"_q || id == u"novagold_amoled"_q);
	const bool preserveChatColors = false;
	const bool stripBlueGrays = isGold
		|| id == u"amoled"_q
		|| id == u"black"_q
		|| id.startsWith(u"novaamber"_q);
	const auto targetPath = cWorkingDir()
		+ u"tdata/novagram_"_q
		+ id
		+ u".tdesktop-theme"_q;
	return ApplyBuiltTheme(
		targetPath,
		s,
		isGold,
		stripBlueGrays,
		preserveChatColors,
		u"// novagram-theme-v7"_q);
}

namespace {

struct ThemeNameEntry {
	const char *id;
	const char *syncName;
};

constexpr ThemeNameEntry kForkThemeMap[] = {
	{ "novagold", "NovaGold" },
	{ "novagold_amoled", "NovaGold AMOLED" },
	{ "novaamber_soft", "NovaAmber Soft" },
	{ "novaamber_amoled", "NovaAmber AMOLED" },
	{ "novaneon", "NovaNeon" },
	{ "catppuccin", "Catppuccin Mocha" },
	{ "dracula", "Dracula" },
	{ "amoled", "AMOLED Dark" },
	{ "black", "Black" },
};

} // namespace

QString CurrentSyncThemeName() {
	if (BlackGreenThemeApplied()) {
		return u"BlackGreen"_q;
	}
	if (NightThemeApplied()) {
		return u"NovaGram Dark"_q;
	}
	const auto curPath = Window::Theme::Background()->themeObject().pathAbsolute;
	for (const auto &e : kForkThemeMap) {
		const auto id = QString::fromLatin1(e.id);
		if (curPath == (cWorkingDir() + u"tdata/novagram_"_q + id + u".tdesktop-theme"_q)) {
			return QString::fromLatin1(e.syncName);
		}
	}
	return Window::Theme::IsNightMode() ? u"Night"_q : u"Day"_q;
}

bool ApplySyncThemeName(const QString &t) {
	if (t == u"BlackGreen"_q) {
		if (!BlackGreenThemeApplied()) {
			Window::Theme::ApplyDefaultWithPath(BlackGreenThemePath());
			Window::Theme::KeepApplied();
		}
		return true;
	}
	if (t == u"NovaGram Dark"_q) {
		if (!NightThemeApplied()) {
			Window::Theme::ApplyDefaultWithPath(NightThemePath());
			Window::Theme::KeepApplied();
		}
		return true;
	}
	for (const auto &e : kForkThemeMap) {
		const auto syncName = QString::fromLatin1(e.syncName);
		if (t == syncName || (qstrcmp(e.id, "amoled") == 0 && t == u"AMOLED"_q)) {
			const auto id = QString::fromLatin1(e.id);
			const auto expected = cWorkingDir() + u"tdata/novagram_"_q + id + u".tdesktop-theme"_q;
			if (Window::Theme::Background()->themeObject().pathAbsolute != expected) {
				return ApplyForkTheme(id);
			}
			return true;
		}
	}
	if (t == u"Night"_q || t == u"Dark Blue"_q) {
		if (!Window::Theme::IsNightMode()) {
			Window::Theme::ToggleNightMode();
			Window::Theme::KeepApplied();
		} else if (BlackGreenThemeApplied() || NightThemeApplied() || CurrentSyncThemeName() != u"Night"_q) {
			Window::Theme::ApplyDefaultWithPath(Window::Theme::NightThemePath());
			Window::Theme::KeepApplied();
		}
		return true;
	}
	if (t == u"Day"_q || t == u"Blue"_q || t == u"Arctic Blue"_q || t == u"NovaGram"_q) {
		if (Window::Theme::IsNightMode()) {
			Window::Theme::ToggleNightMode();
			Window::Theme::KeepApplied();
		} else if (BlackGreenThemeApplied() || NightThemeApplied() || CurrentSyncThemeName() != u"Day"_q) {
			Window::Theme::ApplyDefaultWithPath(QString());
			Window::Theme::KeepApplied();
		}
		return true;
	}
	return false;
}

void StartEnd4Watcher() {
	if (_end4Watcher) {
		return;
	}
	_end4Watcher = new QFileSystemWatcher(&Core::App());
	const auto addWatchPaths = [=] {
		if (!_end4Watcher) {
			return;
		}
		const auto filePath = End4ColorsJsonPath();
		if (QFileInfo::exists(filePath) && !_end4Watcher->files().contains(filePath)) {
			_end4Watcher->addPath(filePath);
		}
		auto dirPath = QFileInfo(filePath).absolutePath();
		while (!dirPath.isEmpty() && !QFileInfo::exists(dirPath)) {
			const auto parent = QFileInfo(dirPath).absolutePath();
			if (parent == dirPath) {
				dirPath.clear();
				break;
			}
			dirPath = parent;
		}
		if (!dirPath.isEmpty() && !_end4Watcher->directories().contains(dirPath)) {
			_end4Watcher->addPath(dirPath);
		}
	};
	addWatchPaths();

	if (!_end4DebounceTimer) {
		_end4DebounceTimer = new QTimer(&Core::App());
		_end4DebounceTimer->setSingleShot(true);
		_end4DebounceTimer->setInterval(250);
		QObject::connect(_end4DebounceTimer, &QTimer::timeout, [=] {
			if (!End4SyncEnabled()) {
				return;
			}
			if (!End4SyncApplied()) {
				SetEnd4SyncEnabled(false);
				return;
			}
			addWatchPaths();
			if (End4Available()) {
				GenerateAndApplyEnd4Theme();
			}
		});
	}

	const auto triggerDebounce = [](const QString &) {
		if (_end4DebounceTimer) {
			_end4DebounceTimer->start();
		}
	};
	QObject::connect(_end4Watcher, &QFileSystemWatcher::fileChanged, _end4Watcher, triggerDebounce);
	QObject::connect(_end4Watcher, &QFileSystemWatcher::directoryChanged, _end4Watcher, triggerDebounce);
}

void StartNoctaliaWatcher() {
	if (_noctaliaWatcher) {
		return;
	}
	const auto watchPaths = [] {
		return QVector<QString>{
			NoctaliaKittyThemePath(),
			NoctaliaBtopThemePath(),
			ConfigHome() + u"/gtk-4.0/colors.css"_q,
			ConfigHome() + u"/gtk-3.0/colors.css"_q,
			NoctaliaStateSettingsPath(),
		};
	};
	_noctaliaWatcher = new QFileSystemWatcher(&Core::App());
	const auto addWatchPaths = [=] {
		if (!_noctaliaWatcher) {
			return;
		}
		for (const auto &filePath : watchPaths()) {
			const auto info = QFileInfo(filePath);
			if (info.exists() && !_noctaliaWatcher->files().contains(filePath)) {
				_noctaliaWatcher->addPath(filePath);
			}
			auto dirPath = info.absolutePath();
			while (!dirPath.isEmpty() && !QFileInfo::exists(dirPath)) {
				const auto parent = QFileInfo(dirPath).absolutePath();
				if (parent == dirPath) {
					dirPath.clear();
					break;
				}
				dirPath = parent;
			}
			if (!dirPath.isEmpty() && !_noctaliaWatcher->directories().contains(dirPath)) {
				_noctaliaWatcher->addPath(dirPath);
			}
		}
	};
	addWatchPaths();
	if (!_noctaliaDebounceTimer) {
		_noctaliaDebounceTimer = new QTimer(&Core::App());
		_noctaliaDebounceTimer->setSingleShot(true);
		_noctaliaDebounceTimer->setInterval(250);
		QObject::connect(_noctaliaDebounceTimer, &QTimer::timeout, [=] {
			if (!NoctaliaSyncEnabled()) {
				return;
			}
			if (!NoctaliaSyncApplied()) {
				SetNoctaliaSyncEnabled(false);
				return;
			}
			addWatchPaths();
			if (NoctaliaAvailable()) {
				GenerateAndApplyNoctaliaTheme();
			}
		});
	}
	const auto triggerDebounce = [](const QString &) {
		if (_noctaliaDebounceTimer) {
			_noctaliaDebounceTimer->start();
		}
	};
	QObject::connect(_noctaliaWatcher, &QFileSystemWatcher::fileChanged, _noctaliaWatcher, triggerDebounce);
	QObject::connect(_noctaliaWatcher, &QFileSystemWatcher::directoryChanged, _noctaliaWatcher, triggerDebounce);
}

void CheckNoctaliaSyncStartup() {
	if (NoctaliaSyncEnabled()) {
		if (!NoctaliaSyncApplied()) {
			SetNoctaliaSyncEnabled(false);
		} else {
			StartNoctaliaWatcher();
			if (NoctaliaAvailable()) {
				GenerateAndApplyNoctaliaTheme();
			}
		}
	}
}

void CheckEnd4SyncStartup() {
	if (End4SyncEnabled()) {
		if (!End4SyncApplied()) {
			SetEnd4SyncEnabled(false);
		} else {
			StartEnd4Watcher();
			if (End4Available()) {
				GenerateAndApplyEnd4Theme();
				return;
			}
		}
	}
	const auto curPath = Window::Theme::Background()->themeObject().pathAbsolute;
	for (const auto &e : kForkThemeMap) {
		const auto id = QString::fromLatin1(e.id);
		if (curPath == (cWorkingDir() + u"tdata/novagram_"_q + id + u".tdesktop-theme"_q)) {
			QFile f(curPath);
			if (f.open(QIODevice::ReadOnly)) {
				zlib::FileToRead reader(f.readAll());
				const auto c = QString::fromUtf8(reader.readFileContent("colors.tdesktop-theme", 0, 1024 * 1024));
				reader.close();
				if (!c.contains(u"historyPeerSavedMessagesBg:"_q)
						|| !c.contains(u"dialogsUnreadFgMuted:"_q)
						|| !c.contains(u"groupCallLive1:"_q)
						|| !c.contains(u"novagram-theme-v7"_q)
						|| c.contains(u"dialogsUnreadFgMuted: #f9c80e"_q)) {
					ApplyForkTheme(id);
				}
			}
			break;
		}
	}
}

} // namespace Novagram
