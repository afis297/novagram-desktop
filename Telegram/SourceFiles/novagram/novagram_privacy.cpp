/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_privacy.h"
#include "novagram/novagram_paths.h"

#include "core/application.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "main/main_domain.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "data/data_session.h"
#include "data/data_peer.h"
#include "window/window_controller.h"
#include "window/main_window.h"
#include "window/window_session_controller.h"
#include "mainwidget.h"
#include <rpl/variable.h>

#include <QtGui/QPainter>
#include <QtGui/QFont>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Novagram::Privacy {
namespace {

QString ConfigFilePath() {
	return DataFilePath(u"novagram_privacy.json"_q);
}

rpl::variable<bool> &ScreenshotModeVar() {
	static rpl::variable<bool> var = []() {
		bool mode = false;
		auto file = QFile(ConfigFilePath());
		if (file.open(QIODevice::ReadOnly)) {
			const auto doc = QJsonDocument::fromJson(file.readAll());
			if (doc.isObject()) {
				mode = doc.object()[u"screenshotMode"_q].toBool();
			}
		}
		return mode;
	}();
	return var;
}

void Save() {
	const auto path = ConfigFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		auto obj = QJsonObject();
		obj[u"screenshotMode"_q] = ScreenshotModeVar().current();
		file.write(QJsonDocument(obj).toJson());
		file.commit();
	}
}

const QColor kAvatarPalette[] = {
	QColor(0x5c, 0x6b, 0xc0), // Indigo
	QColor(0x26, 0xa6, 0x9a), // Teal
	QColor(0xef, 0x53, 0x50), // Red
	QColor(0xab, 0x47, 0xbc), // Purple
	QColor(0xff, 0xa7, 0x26), // Orange
	QColor(0x42, 0xa5, 0xf5), // Blue
	QColor(0x66, 0xbb, 0x6a), // Green
	QColor(0x8d, 0x6e, 0x63), // Brown
	QColor(0x78, 0x90, 0x9c), // Blue grey
	QColor(0xec, 0x40, 0x7a), // Pink
	QColor(0x26, 0xc6, 0xda), // Cyan
	QColor(0x7e, 0x57, 0xc2), // Deep purple
};

const QString kUserNamesEn[] = {
	u"Alex"_q, u"Jordan"_q, u"Taylor"_q, u"Morgan"_q,
	u"Sam"_q, u"Chris"_q, u"Pat"_q, u"Robin"_q,
	u"Casey"_q, u"Riley"_q, u"Jamie"_q, u"Avery"_q,
};

const QString kUserNamesRu[] = {
	u"Саша"_q, u"Женя"_q, u"Валера"_q, u"Марго"_q,
	u"Костя"_q, u"Аня"_q, u"Петя"_q, u"Рита"_q,
	u"Кира"_q, u"Рома"_q, u"Юля"_q, u"Вова"_q,
};

// MaskedName runs for every peer on every repaint, and Lang::Id() builds a
// fresh QString each call, so the answer is cached and refreshed only when
// the interface language actually changes.
bool RussianCached = false;
rpl::lifetime RussianLifetime;

[[nodiscard]] bool IsRussian() {
	if (!RussianLifetime) {
		auto &instance = Lang::GetInstance();
		RussianCached = instance.id().startsWith(u"ru"_q);
		instance.idChanges(
		) | rpl::on_next([](const QString &id) {
			RussianCached = id.startsWith(u"ru"_q);
		}, RussianLifetime);
	}
	return RussianCached;
}

} // namespace

bool IsScreenshotMode() {
	return ScreenshotModeVar().current();
}

void SetScreenshotMode(bool enabled) {
	if (ScreenshotModeVar().current() != enabled) {
		ScreenshotModeVar() = enabled;
		Save();

		if (Core::App().domain().started()) {
			for (const auto &accountWithIndex : Core::App().domain().accounts()) {
				if (const auto session = accountWithIndex.account->maybeSession()) {
					session->data().invalidatePrivacyViews();
				}
			}
			Core::App().domain().notifyUnreadBadgeChanged();
			if (const auto window = Core::App().activeWindow()) {
				if (const auto sessionController = window->sessionController()) {
					if (const auto peer = sessionController->activeChatCurrent().peer()) {
						sessionController->showPeerHistory(
							peer->id,
							Window::SectionShow(Window::SectionShow::Way::ClearStack));
					}
					sessionController->content()->update();
				}
				window->widget()->update();
			}
		}
	}
}

void ToggleScreenshotMode() {
	SetScreenshotMode(!IsScreenshotMode());
}

rpl::producer<bool> ScreenshotModeValue() {
	return ScreenshotModeVar().value();
}

QString MaskedName(uint64 peerBareId, bool isUser, bool isChannel) {
	const auto hash = uint32(peerBareId ^ (peerBareId >> 16));
	const auto num = uint32(peerBareId % 1000);
	const auto isRu = IsRussian();
	if (isChannel) {
		return (isRu ? u"Канал #%1"_q : u"Channel #%1"_q).arg(num);
	} else if (!isUser) {
		return (isRu ? u"Группа #%1"_q : u"Group #%1"_q).arg(num);
	}
	const auto name = isRu
		? kUserNamesRu[hash % 12]
		: kUserNamesEn[hash % 12];
	return u"%1 #%2"_q.arg(name).arg(num);
}

QString MaskedUsername(uint64 peerBareId) {
	return u"anon_%1"_q.arg(peerBareId % 10000);
}

void PaintMaskedUserpic(
		QPainter &p,
		uint64 peerBareId,
		QPoint pos,
		int size,
		bool circle) {
	if (size <= 0) return;

	const auto hash = uint32(peerBareId ^ (peerBareId >> 16));
	const auto &color = kAvatarPalette[hash % 12];

	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(Qt::NoPen);
	p.setBrush(color);

	const auto rect = QRect(pos, QSize(size, size));
	if (circle) {
		p.drawEllipse(rect);
	} else {
		p.drawRoundedRect(rect, size / 4, size / 4);
	}

	// Draw initial letter
	p.setPen(Qt::white);
	auto font = p.font();
	font.setBold(true);
	font.setPixelSize(std::max(size / 2, 8));
	p.setFont(font);

	const auto letter = QString(QChar('A' + (hash % 26)));
	p.drawText(rect, Qt::AlignCenter, letter);

	p.restore();
}

TextWithEntities MaskText(const TextWithEntities &original) {
	if (!IsScreenshotMode() || original.text.isEmpty()) {
		return original;
	}
	auto result = TextWithEntities();
	result.text = original.text;
	result.entities = { EntityInText(
		EntityType::Spoiler,
		0,
		int(original.text.size())) };
	return result;
}

} // namespace Novagram::Privacy
