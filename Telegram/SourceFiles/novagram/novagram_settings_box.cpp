/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_settings_box.h"
#include "novagram/novagram_build_info.h"
#include "novagram/novagram_updater.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_theme.h"
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_keep.h"
#include "novagram/novagram_privacy.h"
#include "novagram/novagram_tags.h"
#include "novagram/novagram_tags_box.h"
#include "novagram/novagram_filters.h"
#include "novagram/novagram_tgws.h"
#include "novagram/novagram_voice_filter.h"
#include "core/branding.h"
#include "core/core_settings_proxy.h"
#include "mtproto/mtproto_proxy_data.h"
#include "ui/toast/toast.h"
#include "ui/painter.h"
#include <QtCore/QPointer>
#include <QtGui/QGuiApplication>
#include <QtGui/QClipboard>
#include <QtGui/QFontMetricsF>
#include <QtGui/QImage>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtCore/QFile>
#include <QtGui/QPainterPath>
#include <QtSvg/QSvgRenderer>
#include <rpl/event_stream.h>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>

#include "base/options.h"
#include "base/unixtime.h"
#include "chat_helpers/stickers_list_widget.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/path_shift_gradient.h"
#include "window/section_widget.h"
#include "info/downloads/info_downloads_widget.h"
#include "info/info_memento.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/controls/compose_ai_button_factory.h"
#include "ui/layers/generic_box.h"
#include "ui/rp_widget.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"
#include "window/window_controller.h"
#include "window/themes/window_theme.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_info.h"

namespace Novagram {
namespace {

constexpr auto kSettingsBoxWidth = 460;
constexpr auto kMainSettingsBoxWidth = 920;
constexpr auto kSettingsSidebarWidth = 244;
constexpr auto kSettingsShellHeaderHeight = 84;
constexpr auto kSettingsShellMinHeight = 560;
constexpr auto kSettingsShellMaxHeight = 740;
constexpr auto kSettingsShellDefaultHeight = 680;
constexpr auto kContentMarginX = 20;

const auto &SettingsScrollStyle() {
	static const auto st = [] {
		auto result = st::defaultScrollArea;
		result.bg = st::transparent;
		result.bgOver = st::transparent;
		result.barBg = st::scrollBarBg;
		result.barBgOver = st::windowBgActive;
		result.round = 3;
		result.width = 10;
		result.deltax = 3;
		result.deltat = 8;
		result.deltab = 8;
		return result;
	}();
	return st;
}

const auto &SettingsLayerBoxStyle() {
	static const auto st = [] {
		auto result = st::layerBox;
		result.buttonPadding = QMargins(0, 0, 0, 0);
		result.buttonHeight = 0;
		result.margin = QMargins(0, 0, 0, 0);
		return result;
	}();
	return st;
}

void PaintSettingsCard(
		QPainter &p,
		const QRect &r,
		bool over,
		qreal radius = 11.0) {
	auto fill = st::windowBgOver->c;
	fill.setAlpha(over ? 225 : 140);
	auto border = st::windowFg->c;
	border.setAlpha(over ? 34 : 18);
	p.setPen(QPen(border, 1.0));
	p.setBrush(fill);
	p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

class SettingsCloseButton final : public Ui::RippleButton {
public:
	SettingsCloseButton(
		QWidget *parent,
		QString accessibleName,
		Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _name(std::move(accessibleName)) {
		resize(34, 34);
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	QString accessibilityName() override {
		return _name;
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto over = isOver() || isDown();
		if (over) {
			auto bg = st::windowFg->c;
			bg.setAlpha(isDown() ? 30 : 18);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			p.drawRoundedRect(rect(), 10, 10);
		}
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(rect()), 10, 10);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();
		QPen pen(over ? st::windowFg->c : st::windowSubTextFg->c, 1.8);
		pen.setCapStyle(Qt::RoundCap);
		p.setPen(pen);
		const auto c = QRectF(rect()).center();
		constexpr auto d = 5.0;
		p.drawLine(QPointF(c.x() - d, c.y() - d), QPointF(c.x() + d, c.y() + d));
		p.drawLine(QPointF(c.x() + d, c.y() - d), QPointF(c.x() - d, c.y() + d));
		Q_UNUSED(e);
	}

private:
	QString _name;
};

class SettingsVersionButton final : public Ui::RippleButton {
public:
	SettingsVersionButton(
		QWidget *parent,
		QString text,
		Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _text(std::move(text)) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	QString accessibilityName() override {
		return _text;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		return 30;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		if (isOver() || isDown()) {
			auto bg = st::windowFg->c;
			bg.setAlpha(isDown() ? 24 : 14);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			p.drawRoundedRect(rect(), 8, 8);
		}
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			rect().adjusted(10, 0, -10, 0),
			Qt::AlignVCenter | Qt::AlignLeft,
			st::normalFont->elided(_text, std::max(1, width() - 20)));
		Q_UNUSED(e);
	}

private:
	QString _text;
};

void ShowTextPromptBox(
		not_null<Window::SessionController*> controller,
		const QString &title,
		const QString &hint,
		const QString &initial,
		Fn<void(QString)> onSave) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(title));
		if (!hint.isEmpty()) {
			box->addRow(
				object_ptr<Ui::FlatLabel>(box, hint, st::boxDividerLabel),
				st::boxRowPadding);
		}
		const auto field = box->addRow(
			object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				Ui::InputField::Mode::SingleLine,
				rpl::single(QString()),
				initial));
		box->addButton(tr::lng_settings_save(), [=] {
			onSave(field->getLastText().trimmed());
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->setFocusCallback([=] { field->setFocusFast(); });
	}));
}

void ShowToSWarningBox(
		not_null<Window::SessionController*> controller,
		bool isRu,
		Fn<void()> accepted,
		Fn<void()> cancelled) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->boxClosing() | rpl::on_next([=] {
			if (cancelled) {
				cancelled();
			}
		}, box->lifetime());
		box->setTitle(rpl::single(isRu
			? u"Вне правил Telegram"_q
			: u"Outside Telegram rules"_q));
		box->setWidth(st::boxWideWidth);
		const auto container = box->verticalLayout();
		const auto text = isRu
			? u"Функции этого раздела могут нарушать правила и API Terms Telegram: режим призрака, сохранение удалённых и изменённых сообщений, копирование защищённого контента, блокировка рекламы и локальный Premium.\n\nВозможны ограничения API, предупреждение в профиле или ограничение аккаунта."_q
			: u"These features may violate Telegram API Terms and policy: Ghost Mode, keeping deleted and edited messages, copying protected content, ad blocking and Local Premium.\n\nAPI restrictions, a profile warning or account limits are possible."_q;
		container->add(
			object_ptr<Ui::FlatLabel>(container, text, st::boxDividerLabel),
			st::defaultBoxDividerLabelPadding);
		box->addButton(rpl::single(isRu
			? u"Я понимаю риск"_q
			: u"I understand the risk"_q), [=] {
			box->closeBox();
			if (accepted) {
				accepted();
			}
		});
		box->addButton(rpl::single(isRu ? u"Назад"_q : u"Back"_q), [=] {
			box->closeBox();
		});
	}));
}

void ShowBuildTrustBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::GetInstance().id().startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu
			? u"Доверие и версия"_q
			: u"Trust & version"_q));
		box->setWidth(st::boxWideWidth);

		const auto container = box->verticalLayout();
		const auto addInfo = [&](const QString &title, const QString &value) {
			container->add(
				object_ptr<Ui::FlatLabel>(
					container,
					title + u": "_q + value,
					st::boxDividerLabel),
				st::defaultBoxDividerLabelPadding);
		};

		addInfo(
			isRu ? u"Версия NovaGram"_q : u"NovaGram version"_q,
			Novagram::BuildInfo::Version());
		addInfo(
			isRu ? u"Коммит сборки"_q : u"Build commit"_q,
			Novagram::BuildInfo::Commit()
				+ (Novagram::BuildInfo::Dirty()
					? (isRu ? u" (изменённое дерево)"_q : u" (modified tree)"_q)
					: (isRu ? u" (чистое дерево)"_q : u" (clean tree)"_q)));
		addInfo(
			isRu ? u"Время сборки"_q : u"Build time"_q,
			Novagram::BuildInfo::BuildTime());
		addInfo(
			isRu ? u"Файл"_q : u"File"_q,
			Novagram::BuildInfo::ExecutablePath());

		const auto hash = std::make_shared<QString>();
		const auto hashLabel = container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				isRu
					? u"SHA-256: нажмите «Проверить файл»"_q
					: u"SHA-256: press 'Verify file'"_q,
				st::boxDividerLabel),
			st::defaultBoxDividerLabelPadding);
		const auto verifyBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(isRu
					? u"Проверить SHA-256 файла"_q
					: u"Verify file SHA-256"_q),
				st::settingsButtonNoIcon));
		verifyBtn->setClickedCallback([=] {
			QGuiApplication::setOverrideCursor(Qt::WaitCursor);
			*hash = Novagram::BuildInfo::ExecutableSha256();
			QGuiApplication::restoreOverrideCursor();
			hashLabel->setText(u"SHA-256: "_q + *hash);
		});
		const auto copyBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(isRu
					? u"Скопировать отчёт о сборке"_q
					: u"Copy build report"_q),
				st::settingsButtonNoIcon));
		copyBtn->setClickedCallback([=] {
			QGuiApplication::clipboard()->setText(
				Novagram::BuildInfo::Report(*hash));
			Ui::Toast::Show(isRu
				? u"Отчёт о сборке скопирован"_q
				: u"Build report copied"_q);
		});
		container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				isRu
					? u"Сверьте SHA-256 файла с опубликованным релизом и скачивайте обновления только из доверенного источника."_q
					: u"Compare the file SHA-256 with a published release and download updates only from a trusted source."_q,
				st::boxDividerLabel),
			st::defaultBoxDividerLabelPadding);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

class MarksBox final : public Ui::BoxContent {
public:
	MarksBox(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		bool edited)
	: _controller(controller)
	, _edited(edited)
	, _isRu(Lang::GetInstance().id().startsWith(u"ru"_q)) {
	}

protected:
	void prepare() override {
		setTitle(rpl::single(_edited
			? (_isRu ? u"Метка изменённого"_q : u"Edited mark"_q)
			: (_isRu ? u"Метка удалённого"_q : u"Deleted mark"_q)));
		addButton(
			rpl::single(_isRu ? u"Сохранить"_q : u"Save"_q),
			[=] { save(); });
		addButton(
			rpl::single(_isRu ? u"Сбросить"_q : u"Reset"_q),
			[=] {
				(_edited ? OptionEditedMark : OptionDeletedMark).set({});
				Novagram::Tags::TouchSettingsTimestamp();
				Core::App().saveSettingsDelayed();
				closeBox();
			});
		addButton(
			tr::lng_cancel(),
			[=] { closeBox(); });

		const auto content = setInnerWidget(
			object_ptr<Ui::VerticalLayout>(this),
			st::defaultScrollArea);
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				_isRu
					? u"Если пусто, останется стандартная иконка."_q
					: u"Leave empty to keep the default icon."_q,
				st::boxLabel),
			st::boxRowPadding);
		const auto current = _edited
			? OptionEditedMark.value()
			: OptionDeletedMark.value();
		_field = content->add(
			object_ptr<Ui::InputField>(
				content,
				st::defaultInputField,
				Ui::InputField::Mode::SingleLine,
				rpl::single(_edited
					? (_isRu ? u"изменено"_q : u"edited"_q)
					: (_isRu ? u"удалено"_q : u"deleted"_q)),
				current),
			st::boxRowPadding);
		setDimensionsToContent(kSettingsBoxWidth, content);
		_field->setFocusFast();
	}

private:
	void save() {
		const auto text = _field->getLastText().trimmed();
		(_edited ? OptionEditedMark : OptionDeletedMark).set(text);
		Novagram::Tags::TouchSettingsTimestamp();
		Core::App().saveSettingsDelayed();
		closeBox();
	}

	not_null<Window::SessionController*> _controller;
	bool _edited = false;
	bool _isRu = false;
	Ui::InputField *_field = nullptr;
};

enum class SettingsPage {
	General,
	ChatMedia,
	Privacy,
	Themes,
	Appearance,
	Network,
	Sync,
	ToS,
};

struct SettingsSearchItem {
	SettingsPage page = SettingsPage::General;
	QString title;
	QString description;
	QString keywords;
	QString key;
};

class SettingsSearchRegistry final {
public:
	void beginCatalog() {
		_collectOnly = true;
		_currentPage = SettingsPage::General;
		_items.clear();
		_seen.clear();
		_widgets.clear();
	}
	void beginBind(SettingsPage page) {
		_collectOnly = false;
		_currentPage = page;
		_widgets.clear();
	}
	void setPage(SettingsPage page) {
		_currentPage = page;
	}
	void addRow(
		QWidget *widget,
		const QString &title,
		const QString &description,
		const QString &keywords = {}) {
		const auto cleanTitle = title.trimmed();
		if (cleanTitle.isEmpty()) {
			return;
		}
		const auto key = QString::number(int(_currentPage))
			+ u'|'
			+ cleanTitle
			+ u'|'
			+ description;
		if (_collectOnly) {
			if (_seen.insert(key).second) {
				_items.push_back({
					.page = _currentPage,
					.title = cleanTitle,
					.description = description,
					.keywords = keywords,
					.key = key,
				});
			}
		} else if (widget) {
			_widgets[key] = QPointer<QWidget>(widget);
		}
	}
	[[nodiscard]] const std::vector<SettingsSearchItem> &items() const {
		return _items;
	}
	[[nodiscard]] QWidget *findWidget(const QString &key) const {
		const auto i = _widgets.find(key);
		return (i != _widgets.end()) ? i->second.data() : nullptr;
	}

private:
	bool _collectOnly = true;
	SettingsPage _currentPage = SettingsPage::General;
	std::vector<SettingsSearchItem> _items;
	std::set<QString> _seen;
	std::map<QString, QPointer<QWidget>> _widgets;
};

SettingsSearchRegistry *gSettingsSearchRegistry = nullptr;

void RecordSettingRow(
		QWidget *widget,
		const QString &title,
		const QString &description = {},
		const QString &keywords = {}) {
	if (gSettingsSearchRegistry && widget) {
		gSettingsSearchRegistry->addRow(widget, title, description, keywords);
	}
}

void PaintSettingsGlyph(
		QPainter &p,
		QRectF r,
		int kind,
		const QColor &color) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	p.translate(r.x(), r.y());
	const auto side = std::min(r.width(), r.height());
	const auto scale = side / 24.0;
	p.scale(scale, scale);
	QPen pen(color, 1.8);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const auto line = [&](qreal x1, qreal y1, qreal x2, qreal y2) {
		p.drawLine(QPointF(x1, y1), QPointF(x2, y2));
	};
	switch (kind) {
	case 0: {
		line(3.5, 7, 20.5, 7);
		line(3.5, 12, 20.5, 12);
		line(3.5, 17, 20.5, 17);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(8.5, 7), 2.2, 2.2);
		p.drawEllipse(QPointF(15.5, 12), 2.2, 2.2);
		p.drawEllipse(QPointF(8.0, 17), 2.2, 2.2);
	} break;
	case 1: {
		QPainterPath path;
		path.addRoundedRect(QRectF(3.5, 4.5, 17, 12.5), 3.6, 3.6);
		path.moveTo(8, 16.5);
		path.lineTo(6.5, 21);
		path.lineTo(12, 16.8);
		p.drawPath(path);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(8, 10.7), 1.15, 1.15);
		p.drawEllipse(QPointF(12, 10.7), 1.15, 1.15);
		p.drawEllipse(QPointF(16, 10.7), 1.15, 1.15);
	} break;
	case 2: {
		QPainterPath path;
		path.moveTo(12, 3);
		path.lineTo(19, 5.8);
		path.lineTo(19, 11);
		path.cubicTo(19, 15.9, 16.2, 19.4, 12, 21);
		path.cubicTo(7.8, 19.4, 5, 15.9, 5, 11);
		path.lineTo(5, 5.8);
		path.closeSubpath();
		p.drawPath(path);
		line(8.8, 11.8, 11, 14);
		line(11, 14, 15.4, 9.4);
	} break;
	case 3: {
		p.drawEllipse(QRectF(3.5, 3.5, 17, 17));
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(8.2, 9), 1.35, 1.35);
		p.drawEllipse(QPointF(12.4, 7.5), 1.35, 1.35);
		p.drawEllipse(QPointF(16.5, 10.2), 1.35, 1.35);
		p.drawEllipse(QPointF(9.2, 15), 1.35, 1.35);
		p.setBrush(Qt::NoBrush);
		p.setPen(pen);
		p.drawEllipse(QRectF(12.5, 12.5, 5.2, 5.2));
	} break;
	case 4: {
		QPainterPath path;
		path.moveTo(12, 3);
		path.quadTo(12.7, 10.7, 20.5, 12);
		path.quadTo(12.7, 13.3, 12, 21);
		path.quadTo(11.3, 13.3, 3.5, 12);
		path.quadTo(11.3, 10.7, 12, 3);
		p.drawPath(path);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(18, 6), 1.4, 1.4);
	} break;
	case 5: {
		p.drawEllipse(QRectF(3.5, 3.5, 17, 17));
		line(3.5, 12, 20.5, 12);
		p.drawEllipse(QRectF(8, 3.5, 8, 17));
		line(5.2, 7.5, 18.8, 7.5);
		line(5.2, 16.5, 18.8, 16.5);
	} break;
	case 7: {
		QPainterPath path;
		path.moveTo(12, 3.5);
		path.lineTo(21, 19);
		path.lineTo(3, 19);
		path.closeSubpath();
		p.drawPath(path);
		line(12, 9, 12, 13.5);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawEllipse(QPointF(12, 16.3), 1.1, 1.1);
	} break;
	default: {
		p.drawArc(QRectF(4.5, 4.5, 15, 15), 35 * 16, 135 * 16);
		line(17.8, 4.8, 18.8, 8.6);
		line(18.8, 8.6, 15, 8.2);
		p.drawArc(QRectF(4.5, 4.5, 15, 15), 215 * 16, 135 * 16);
		line(6.2, 19.2, 5.2, 15.4);
		line(5.2, 15.4, 9, 15.8);
	} break;
	}
	p.restore();
}

class SettingsNavButton final : public Ui::RippleButton {
public:
	SettingsNavButton(
		QWidget *parent,
		SettingsPage page,
		int glyph,
		QString title,
		bool active,
		Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _page(page)
	, _glyph(glyph)
	, _title(std::move(title))
	, _active(active) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	void setActive(bool active) {
		if (_active != active) {
			_active = active;
			update();
		}
	}
	[[nodiscard]] SettingsPage page() const {
		return _page;
	}
	QString accessibilityName() override {
		return _title;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		return 40;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		const auto isToS = (_page == SettingsPage::ToS);
		const auto warningAccent = QColor(0xE0, 0x8A, 0x2B);
		const auto accent = isToS ? warningAccent : st::windowBgActive->c;
		if (_active) {
			auto c = accent;
			c.setAlpha(36);
			p.setPen(Qt::NoPen);
			p.setBrush(c);
			p.drawRoundedRect(r, 10, 10);
		} else if (over) {
			auto bg = st::windowFg->c;
			bg.setAlpha(isDown() ? 22 : 13);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			p.drawRoundedRect(r, 10, 10);
		}
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(r), 10, 10);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();

		const auto iconRect = QRect(10, (height() - 28) / 2, 28, 28);
		p.setPen(Qt::NoPen);
		if (_active) {
			p.setBrush(accent);
		} else if (isToS) {
			auto warnBg = warningAccent;
			warnBg.setAlpha(34);
			p.setBrush(warnBg);
		} else {
			auto tileBg = st::windowFg->c;
			tileBg.setAlpha(14);
			p.setBrush(tileBg);
		}
		p.drawRoundedRect(iconRect, 8, 8);
		PaintSettingsGlyph(
			p,
			QRectF(iconRect.adjusted(5, 5, -5, -5)),
			_glyph,
			_active
				? (isToS ? QColor(Qt::white) : st::activeButtonFg->c)
				: (isToS ? warningAccent : st::windowSubTextFg->c));
		p.setPen(st::windowFg);
		p.setFont(_active ? st::semiboldFont : st::normalFont);
		p.drawText(
			QRect(48, 0, width() - 56, height()),
			Qt::AlignVCenter | Qt::AlignLeft,
			(_active ? st::semiboldFont : st::normalFont)->elided(
				_title,
				width() - 56));
		Q_UNUSED(e);
	}

private:
	SettingsPage _page;
	int _glyph = 0;
	QString _title;
	bool _active = false;
};

class SettingsToggleRow final : public Ui::RippleButton {
public:
	SettingsToggleRow(
		QWidget *parent,
		QString title,
		QString description,
		bool checked)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _title(std::move(title))
	, _description(std::move(description))
	, _toggle(std::make_unique<Ui::ToggleView>(
		st::settingsButtonNoIcon.toggle,
		checked,
		[this] { update(); })) {
		setPointerCursor(true);
		addClickHandler([this] { setChecked(!this->checked()); });
	}
	[[nodiscard]] bool checked() const {
		return _toggle->checked();
	}
	void setChecked(bool value, bool notify = true) {
		if (_toggle->checked() == value) {
			return;
		}
		_toggle->setChecked(value, anim::type::normal);
		if (notify) {
			_changes.fire(bool(value));
		}
		update();
	}
	[[nodiscard]] rpl::producer<bool> checkedChanges() const {
		return _changes.events();
	}
	QString accessibilityName() override {
		return _title;
	}
	Ui::AccessibilityState accessibilityState() const override {
		return { .checkable = true, .checked = checked() };
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto toggleWidth = _toggle->getSize().width();
		const auto textWidth = std::max(
			1,
			newWidth - 16 - 14 - toggleWidth - 12);
		const auto descHeight = _description.isEmpty()
			? 0
			: int(std::ceil(st::normalFont->metrics().boundingRect(
				QRectF(0, 0, textWidth, 4000),
				Qt::TextWordWrap,
				_description).height()));
		_descHeight = descHeight;
		return 12 + st::semiboldFont->height
			+ (descHeight > 0 ? (4 + descHeight) : 0)
			+ 12;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		PaintSettingsCard(p, r, over);
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(r), 12, 12);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();

		const auto toggleSize = _toggle->getSize();
		const auto textWidth = std::max(
			1,
			width() - 16 - 14 - toggleSize.width() - 12);
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(16, 12, textWidth, st::semiboldFont->height),
			Qt::AlignVCenter | Qt::AlignLeft,
			st::semiboldFont->elided(_title, textWidth));
		if (_descHeight > 0) {
			p.setPen(st::windowSubTextFg);
			p.setFont(st::normalFont);
			p.drawText(
				QRect(
					16,
					12 + st::semiboldFont->height + 4,
					textWidth,
					_descHeight),
				Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
				_description);
		}
		const auto toggleX = width() - 14 - toggleSize.width();
		const auto toggleY = (height() - toggleSize.height()) / 2;
		_toggle->paint(p, toggleX, toggleY, width());
		Q_UNUSED(e);
	}

private:
	QString _title;
	QString _description;
	std::unique_ptr<Ui::ToggleView> _toggle;
	rpl::event_stream<bool> _changes;
	int _descHeight = 0;
};

class SettingsActionRow final : public Ui::RippleButton {
public:
	SettingsActionRow(
		QWidget *parent,
		QString title,
		QString description,
		Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _title(std::move(title))
	, _description(std::move(description)) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	QString accessibilityName() override {
		return _title;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto textWidth = std::max(1, newWidth - 16 - 38);
		const auto descHeight = _description.isEmpty()
			? 0
			: int(std::ceil(st::normalFont->metrics().boundingRect(
				QRectF(0, 0, textWidth, 4000),
				Qt::TextWordWrap,
				_description).height()));
		_descHeight = descHeight;
		return 12 + st::semiboldFont->height
			+ (descHeight > 0 ? (4 + descHeight) : 0)
			+ 12;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		PaintSettingsCard(p, r, over);
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(r), 12, 12);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();

		const auto textWidth = std::max(1, width() - 16 - 38);
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(16, 12, textWidth, st::semiboldFont->height),
			Qt::AlignVCenter | Qt::AlignLeft,
			st::semiboldFont->elided(_title, textWidth));
		if (_descHeight > 0) {
			p.setPen(st::windowSubTextFg);
			p.setFont(st::normalFont);
			p.drawText(
				QRect(
					16,
					12 + st::semiboldFont->height + 4,
					textWidth,
					_descHeight),
				Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
				_description);
		}
		QPen chevron(st::windowSubTextFg->c, 1.8);
		chevron.setCapStyle(Qt::RoundCap);
		chevron.setJoinStyle(Qt::RoundJoin);
		p.setPen(chevron);
		const auto cy = height() / 2;
		const auto cx = width() - 24;
		p.drawLine(QPointF(cx - 3, cy - 5), QPointF(cx + 2, cy));
		p.drawLine(QPointF(cx + 2, cy), QPointF(cx - 3, cy + 5));
		Q_UNUSED(e);
	}

private:
	QString _title;
	QString _description;
	int _descHeight = 0;
};

class SettingsSearchResultRow final : public Ui::RippleButton {
public:
	SettingsSearchResultRow(
		QWidget *parent,
		const SettingsSearchItem &item,
		const QString &pageTitle,
		Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _title(item.title)
	, _description(item.description)
	, _pageTitle(pageTitle) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	QString accessibilityName() override {
		return _title;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto descWidth = std::max(1, newWidth - 16 - 38);
		const auto descHeight = _description.isEmpty()
			? 0
			: int(std::ceil(st::normalFont->metrics().boundingRect(
				QRectF(0, 0, descWidth, 4000),
				Qt::TextWordWrap,
				_description).height()));
		_descHeight = descHeight;
		return 12 + st::semiboldFont->height
			+ (descHeight > 0 ? (4 + descHeight) : 0)
			+ 12;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		PaintSettingsCard(p, r, over);
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(r), 12, 12);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();

		const auto pageRight = width() - 24 - 6 - 8;
		const auto pageMaxWidth = std::max(1, width() / 2);
		const auto pageWidth = std::min(
			pageMaxWidth,
			int(std::ceil(st::normalFont->width(_pageTitle))) + 4);
		const auto pageLeft = pageRight - pageWidth;
		const auto textHeight = std::max(
			st::semiboldFont->height,
			st::normalFont->height);
		const auto titleWidth = std::max(1, pageLeft - 10 - 16);
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(16, 12, titleWidth, textHeight),
			Qt::AlignVCenter | Qt::AlignLeft,
			st::semiboldFont->elided(_title, titleWidth));
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(pageLeft, 12, pageWidth, textHeight),
			Qt::AlignVCenter | Qt::AlignRight,
			st::normalFont->elided(_pageTitle, pageWidth));
		if (_descHeight > 0) {
			const auto descWidth = std::max(1, width() - 16 - 38);
			p.drawText(
				QRect(
					16,
					12 + st::semiboldFont->height + 4,
					descWidth,
					_descHeight),
				Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
				_description);
		}
		QPen chevron(st::windowSubTextFg->c, 1.8);
		chevron.setCapStyle(Qt::RoundCap);
		chevron.setJoinStyle(Qt::RoundJoin);
		p.setPen(chevron);
		const auto cy = height() / 2;
		const auto cx = width() - 24;
		p.drawLine(QPointF(cx - 3, cy - 5), QPointF(cx + 2, cy));
		p.drawLine(QPointF(cx + 2, cy), QPointF(cx - 3, cy + 5));
		Q_UNUSED(e);
	}

private:
	QString _title;
	QString _description;
	QString _pageTitle;
	int _descHeight = 0;
};

class SettingsSearchOverlay final : public Ui::RpWidget {
public:
	SettingsSearchOverlay(
		QWidget *parent,
		const std::vector<SettingsSearchItem> &items,
		Fn<QString(SettingsPage)> pageTitle,
		Fn<void(const SettingsSearchItem&)> onActivate,
		bool isRu)
	: Ui::RpWidget(parent)
	, _items(items)
	, _pageTitle(std::move(pageTitle))
	, _onActivate(std::move(onActivate))
	, _isRu(isRu) {
		_header = Ui::CreateChild<Ui::FlatLabel>(
			this,
			_isRu ? u"Поиск по настройкам"_q : u"Search settings"_q,
			st::boxTitle);
		_header->show();
		_hint = Ui::CreateChild<Ui::FlatLabel>(
			this,
			QString(),
			st::boxDividerLabel);
		_hint->show();
		_scroll = Ui::CreateChild<Ui::ScrollArea>(this, SettingsScrollStyle());
		_scroll->show();
		_layout = _scroll->setOwnedWidget(
			object_ptr<Ui::VerticalLayout>(_scroll));
		sizeValue() | rpl::on_next([=](QSize) {
			relayout();
		}, lifetime());
		rebuild();
	}
	void setQuery(const QString &query) {
		const auto normalized = query.trimmed().toLower();
		if (_query == normalized) {
			return;
		}
		_query = normalized;
		rebuild();
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		p.fillRect(rect(), st::boxBg);
		Q_UNUSED(e);
	}

private:
	void relayout() {
		const auto w = width();
		const auto h = height();
		if (w <= 0 || h <= 0 || !_header || !_hint || !_scroll) {
			return;
		}
		const auto textWidth = std::max(1, w - kContentMarginX * 2);
		_header->resizeToWidth(textWidth);
		_header->moveToLeft(kContentMarginX, 20);
		_hint->resizeToWidth(textWidth);
		_hint->moveToLeft(kContentMarginX, 20 + _header->height() + 4);
		const auto scrollTop = 20 + _header->height() + 8 + _hint->height() + 12;
		_scroll->setGeometry(
			0,
			scrollTop,
			std::max(1, w),
			std::max(1, h - scrollTop - 12));
		updateLayoutWidth();
	}
	void updateLayoutWidth() {
		if (!_layout || !_scroll) {
			return;
		}
		const auto viewport = _scroll->viewport();
		const auto width = viewport ? viewport->width() : _scroll->width();
		if (width > 0) {
			_layout->resizeToWidth(std::max(1, width));
		}
	}
	void rebuild() {
		if (!_layout || !_scroll || !_hint) {
			return;
		}
		_layout->clear();
		if (_query.isEmpty()) {
			_hint->setText(_isRu
				? u"Введите название настройки или функции"_q
				: u"Start typing a setting or feature name"_q);
			_layout->add(
				object_ptr<Ui::FlatLabel>(
					_layout,
					_isRu
						? u"Например: «аватар», «прокси», «тема», «расшифровка»"_q
						: u"Try: avatar, proxy, theme, transcription"_q,
					st::boxDividerLabel),
				style::margins(kContentMarginX, 16, kContentMarginX, 16));
			relayout();
			_scroll->scrollToY(0);
			return;
		}
		const auto tokens = _query.split(QChar(u' '), Qt::SkipEmptyParts);
		auto matches = std::vector<const SettingsSearchItem*>();
		for (const auto &item : _items) {
			const auto page = _pageTitle(item.page);
			const auto haystack = (item.title
				+ u' '
				+ item.description
				+ u' '
				+ item.keywords
				+ u' '
				+ page).toLower();
			auto ok = true;
			for (const auto &token : tokens) {
				if (!token.isEmpty() && !haystack.contains(token)) {
					ok = false;
					break;
				}
			}
			if (ok) {
				matches.push_back(&item);
			}
		}
		const auto score = [&](const SettingsSearchItem *item) {
			const auto title = item->title.toLower();
			auto result = 0;
			for (const auto &token : tokens) {
				if (title.startsWith(token)) {
					result += 3;
				} else if (title.contains(token)) {
					result += 2;
				} else {
					result += 1;
				}
			}
			return result;
		};
		std::stable_sort(
			matches.begin(),
			matches.end(),
			[&](const SettingsSearchItem *a, const SettingsSearchItem *b) {
				return score(a) > score(b);
			});
		if (matches.empty()) {
			_hint->setText(_isRu ? u"Ничего не найдено"_q : u"Nothing found"_q);
			_layout->add(
				object_ptr<Ui::FlatLabel>(
					_layout,
					_isRu
						? u"Попробуйте другое слово или проверьте раскладку."_q
						: u"Try another word or check the keyboard layout."_q,
					st::boxDividerLabel),
				style::margins(kContentMarginX, 16, kContentMarginX, 16));
		} else {
			_hint->setText(_isRu
				? u"Найдено настроек: %1"_q.arg(matches.size())
				: u"Settings found: %1"_q.arg(matches.size()));
			for (const auto *item : matches) {
				const auto copy = *item;
				const auto page = _pageTitle(copy.page);
				_layout->add(
					object_ptr<SettingsSearchResultRow>(
						_layout,
						copy,
						page,
						[=] { _onActivate(copy); }),
					style::margins(kContentMarginX, 3, kContentMarginX, 3));
			}
		}
		relayout();
		_scroll->scrollToY(0);
	}

	const std::vector<SettingsSearchItem> &_items;
	Fn<QString(SettingsPage)> _pageTitle;
	Fn<void(const SettingsSearchItem&)> _onActivate;
	bool _isRu = false;
	QString _query;
	Ui::FlatLabel *_header = nullptr;
	Ui::FlatLabel *_hint = nullptr;
	Ui::ScrollArea *_scroll = nullptr;
	QPointer<Ui::VerticalLayout> _layout;
};

const auto &SettingsSearchFieldStyle() {
	static const auto st = [] {
		auto result = st::dialogsFilter;
		result.textBg = st::windowBgOver;
		result.textBgActive = st::boxBg;
		result.textFg = st::windowFg;
		result.textMargins = QMargins(34, 8, 12, 8);
		result.placeholderFg = st::windowSubTextFg;
		result.placeholderFgActive = st::windowSubTextFg;
		result.placeholderAlign = style::al_left;
		result.placeholderMargins = QMargins(34, 0, 12, 0);
		result.placeholderScale = 0.;
		result.placeholderShift = -50;
		result.placeholderFont = st::normalFont;
		result.border = 1;
		result.borderActive = 1;
		result.borderFg = st::windowBgOver;
		result.borderFgActive = st::windowBgActive;
		result.borderRadius = 10;
		result.heightMin = 36;
		return result;
	}();
	return st;
}

void AddDescription(
		not_null<Ui::VerticalLayout*> container,
		const QString &desc) {
	if (desc.isEmpty()) {
		return;
	}
	auto pad = st::settingsCheckboxPadding;
	pad.setTop(0);
	pad.setBottom(st::settingsCheckboxPadding.bottom() + 2);
	container->add(
		object_ptr<Ui::FlatLabel>(container, desc, st::boxDividerLabel),
		pad);
}

SettingsToggleRow *AddToggle(
		not_null<Ui::VerticalLayout*> container,
		bool isRu,
		base::options::toggle &opt,
		const QString &titleRu,
		const QString &titleEn,
		const QString &descRu = QString(),
		const QString &descEn = QString()) {
	const auto title = isRu ? titleRu : titleEn;
	const auto description = isRu ? descRu : descEn;
	const auto row = container->add(
		object_ptr<SettingsToggleRow>(
			container,
			title,
			description,
			opt.value()),
		style::margins(kContentMarginX, 3, kContentMarginX, 3));
	RecordSettingRow(row, title, description);
	row->checkedChanges(
	) | rpl::on_next([&opt](bool checked) {
		opt.set(checked);
		Novagram::Tags::TouchSettingsTimestamp();
		Core::App().saveSettingsDelayed();
	}, row->lifetime());
	return row;
}

SettingsToggleRow *AddBaseToggle(
		not_null<Ui::VerticalLayout*> container,
		bool isRu,
		const char optionId[],
		const QString &titleRu,
		const QString &titleEn,
		const QString &descRu = QString(),
		const QString &descEn = QString()) {
	auto &opt = base::options::lookup<bool>(optionId);
	const auto title = isRu ? titleRu : titleEn;
	const auto description = isRu ? descRu : descEn;
	const auto row = container->add(
		object_ptr<SettingsToggleRow>(
			container,
			title,
			description,
			opt.value()),
		style::margins(kContentMarginX, 3, kContentMarginX, 3));
	RecordSettingRow(row, title, description);
	row->checkedChanges(
	) | rpl::on_next([optionId](bool checked) {
		base::options::lookup<bool>(optionId).set(checked);
		Novagram::Tags::TouchSettingsTimestamp();
		Core::App().saveSettingsDelayed();
	}, row->lifetime());
	return row;
}

SettingsActionRow *AddActionRow(
		not_null<Ui::VerticalLayout*> container,
		const QString &title,
		const QString &description,
		Fn<void()> onClick) {
	const auto row = container->add(
		object_ptr<SettingsActionRow>(
			container,
			title,
			description,
			std::move(onClick)),
		style::margins(kContentMarginX, 3, kContentMarginX, 3));
	RecordSettingRow(row, title, description);
	return row;
}

void FillGeneral(
		not_null<Ui::VerticalLayout*> container,
		bool isRu,
		not_null<Window::SessionController*> controller) {
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Отображение и профиль"_q : u"Display & profile"_q));
	AddToggle(container, isRu, OptionShowSecondsInMessages,
		u"Секунды во времени сообщений"_q,
		u"Seconds in message time"_q,
		u"Формат ЧЧ:ММ:СС."_q,
		u"HH:MM:SS format."_q);
	AddToggle(container, isRu, OptionDisableNumberRounding,
		u"Точные числа без сокращений"_q,
		u"Exact numbers without rounding"_q,
		u"Показывать 12 345 вместо 12.3K у просмотров и подписчиков."_q,
		u"Show 12,345 instead of 12.3K for views and subscribers."_q);
	AddToggle(container, isRu, OptionHidePhoneNumber,
		u"Скрывать номер телефона"_q,
		u"Hide phone number"_q,
		u"Маскирует ваш номер в профиле и настройках."_q,
		u"Masks your phone number in profile and settings."_q);
	AddToggle(container, isRu, OptionShowIdAndDcInProfile,
		u"Показывать ID и DC в профиле"_q,
		u"Show ID and DC in profile"_q);

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Папки и навигация"_q : u"Folders & navigation"_q));
	AddToggle(container, isRu, OptionHideFolderCounters,
		u"Скрывать счётчики папок"_q,
		u"Hide folder counters"_q,
		u"Убирает бейджи непрочитанных на вкладках папок."_q,
		u"Hides unread badges on folder tabs."_q);
	AddToggle(container, isRu, OptionHideAllChatsTab,
		u"Скрыть вкладку «Все чаты»"_q,
		u"Hide «All Chats» tab"_q,
		u"Работает, если есть другие папки."_q,
		u"Works when custom folders exist."_q);
	AddToggle(container, isRu, OptionChannelsToChatsFirst,
		u"Сначала добавлять каналы в чаты"_q,
		u"Add channels to Chats first"_q,
		u"При вступлении по ссылке канал попадает в чаты, а не в новости."_q,
		u"Joining a channel by link adds it to Chats instead of News."_q);
	AddToggle(container, isRu, OptionHideNews,
		u"Скрыть «Новости»"_q,
		u"Hide «News»"_q,
		u"Убирает пункт «Новости» из меню и панели каналов."_q,
		u"Removes the News entry from the menu and channel bar."_q);
	AddToggle(container, isRu, OptionBottomFolderTabs,
		u"Вкладки папок внизу"_q,
		u"Folder tabs at the bottom"_q,
		u"Горизонтальная панель под списком чатов вместо боковой."_q,
		u"Horizontal bar below the chat list instead of the sidebar."_q);
	AddToggle(container, isRu, OptionNextUnreadShortcut,
		u"Alt+↑/↓ к следующему непрочитанному"_q,
		u"Alt+Up/Down: next unread"_q);
	AddToggle(container, isRu, OptionUnlimitedLocalFolders,
		u"Папки и закрепы без лимитов"_q,
		u"Unlimited folders & pins"_q,
		u"Локальные папки и закрепы сверх ограничений."_q,
		u"Extra local folders and pinned chats."_q);
	AddToggle(container, isRu, OptionUnlimitedSavedGifs,
		u"GIF без лимитов (локально)"_q,
		u"Unlimited saved GIFs (local)"_q,
		u"Не удалять старые GIF сверх лимита Telegram."_q,
		u"Keep old GIFs locally above the Telegram limit."_q);

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Поведение и текст"_q : u"Behavior & text"_q));
	AddToggle(container, isRu, OptionOpenLinksWithoutConfirm,
		u"Открывать ссылки без запроса"_q,
		u"Open links without confirm"_q);
	AddToggle(container, isRu, OptionStripBotLinkParams,
		u"Чистить параметры ботовых ссылок"_q,
		u"Strip bot link parameters"_q,
		u"Убирает ?start= и реферальные параметры."_q,
		u"Removes ?start= and referral parameters."_q);
	AddToggle(container, isRu, OptionSendWithoutFormatting,
		u"Отправка без форматирования"_q,
		u"Send without formatting"_q);
	AddToggle(container, isRu, OptionDisableGlobalSearch,
		u"Отключить глобальный поиск"_q,
		u"Disable global search"_q,
		u"Скрывает публичные чаты и людей из поиска."_q,
		u"Hides public peers from search."_q);
	AddToggle(container, isRu, OptionDisableCloudDrafts,
		u"Не синхронизировать черновики"_q,
		u"Disable cloud drafts"_q,
		u"Не отправляет черновики на сервер Telegram."_q,
		u"Does not sync drafts to Telegram cloud."_q);
	AddToggle(container, isRu, OptionAutoArchiveNonContacts,
		u"Автоархив чатов от неконтактов"_q,
		u"Auto-archive non-contacts"_q);
	AddToggle(container, isRu, OptionPanguOnSend,
		u"Пробелы CJK при отправке"_q,
		u"CJK spacing on send"_q,
		u"Добавляет пробел между латиницей и иероглифами."_q,
		u"Adds spaces between CJK and Latin characters."_q);
	AddToggle(container, isRu, OptionPanguOnReceive,
		u"Пробелы CJK во входящих"_q,
		u"CJK spacing on receive"_q);
	AddBaseToggle(container, isRu, "zalgo-filter",
		u"Фильтр Zalgo-символов"_q,
		u"Zalgo text filter"_q,
		u"Схлопывает лишние диакритические знаки во входящих сообщениях."_q,
		u"Collapses excessive combining diacritic marks in incoming messages."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Загрузки"_q : u"Downloads"_q));
	AddActionRow(
		container,
		isRu ? u"Менеджер загрузок"_q : u"Download manager"_q,
		isRu
			? u"Активные загрузки, скорость, отмена и история."_q
			: u"Active downloads, speed, cancel and history."_q,
		[=] {
			controller->showSection(
				Info::Downloads::Make(controller->session().user()));
		});
}

constexpr auto kPreviewChannelId = ChannelId(0xFFFFFFF042ULL);

class ChatPreviewDelegate final : public HistoryView::DefaultElementDelegate {
public:
	ChatPreviewDelegate(
		not_null<QWidget*> parent,
		not_null<Ui::ChatStyle*> st,
		Fn<void()> update)
	: _parent(parent)
	, _pathGradient(HistoryView::MakePathShiftGradient(st, std::move(update))) {
	}

	bool elementAnimationsPaused() override {
		return !_parent->window()->isActiveWindow();
	}
	not_null<Ui::PathShiftGradient*> elementPathShiftGradient() override {
		return _pathGradient.get();
	}
	HistoryView::Context elementContext() override {
		return HistoryView::Context::History;
	}

private:
	const not_null<QWidget*> _parent;
	const std::unique_ptr<Ui::PathShiftGradient> _pathGradient;
};

class RealChatPreview final : public Ui::RpWidget {
public:
	RealChatPreview(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		bool isRu)
	: Ui::RpWidget(parent)
	, _session(&controller->session())
	, _fake(_session->data().channel(kPreviewChannelId))
	, _history(_fake->owner().history(_fake))
	, _theme(controller->defaultChatTheme())
	, _style(std::make_shared<Ui::ChatStyle>(_session->colorIndicesValue()))
	, _delegate(std::make_unique<ChatPreviewDelegate>(
		this,
		_style.get(),
		[=] { update(); }))
	, _isRu(isRu) {
		_fake->setName(isRu ? u"Анна"_q : u"Anna"_q, QString());
		_style->apply(_theme.get());

		const auto now = base::unixtime::now();
		_replyToItem = _history->addNewLocalMessage({
			.id = MsgId(19041),
			.flags = MessageFlag::FakeHistoryItem | MessageFlag::HasFromId,
			.from = _fake->id,
			.date = now - 120,
		}, TextWithEntities{
			_isRu ? u"Как тебе тема?"_q : u"How's the theme?"_q,
		}, MTP_messageMediaEmpty());

		_inItem = _history->addNewLocalMessage({
			.id = MsgId(19043),
			.flags = MessageFlag::FakeHistoryItem
				| MessageFlag::HasFromId
				| MessageFlag::HasReplyInfo,
			.from = _fake->id,
			.replyTo = FullReplyTo{ .messageId = _replyToItem->fullId() },
			.date = now - 60,
		}, TextWithEntities{
			_isRu ? u"Привет! Выглядит отлично."_q : u"Hey! Looks great."_q,
		}, MTP_messageMediaEmpty());

		_outItem = _history->addNewLocalMessage({
			.id = MsgId(19045),
			.flags = MessageFlag::FakeHistoryItem
				| MessageFlag::Outgoing
				| MessageFlag::HasFromId
				| MessageFlag::HasReplyInfo,
			.from = _session->userPeerId(),
			.replyTo = FullReplyTo{ .messageId = _inItem->fullId() },
			.date = now,
		}, TextWithEntities{
			_isRu ? u"Отлично!"_q : u"Looks great!"_q,
		}, MTP_messageMediaEmpty());

		Window::Theme::Background()->updates(
		) | rpl::on_next([=] {
			_style->apply(_theme.get());
			refresh();
		}, lifetime());

		_session->data().viewRepaintRequest(
		) | rpl::on_next([=](Data::RequestViewRepaint data) {
			if (data.view == _inView.get() || data.view == _outView.get()) {
				update();
			}
		}, lifetime());

		widthValue() | rpl::on_next([=](int w) {
			if (w > 0) {
				relayoutElements(w);
			}
		}, lifetime());

		rebuildViews();
	}

	~RealChatPreview() override {
		_outView = nullptr;
		_inView = nullptr;
		_outItem->destroy();
		_inItem->destroy();
		_replyToItem->destroy();
	}

	void refresh() {
		// Release views before replacing delegate; rebuild ChatStyle for live OptionBubbleRadius.
		_outView = nullptr;
		_inView = nullptr;
		_style = std::make_shared<Ui::ChatStyle>(_session->colorIndicesValue());
		_style->apply(_theme.get());
		_delegate = std::make_unique<ChatPreviewDelegate>(
			this,
			_style.get(),
			[=] { update(); });
		rebuildViews();
		update();
	}

protected:
	int resizeGetHeight(int newWidth) override {
		if (newWidth > 0) {
			relayoutElements(newWidth);
		}
		return std::max(120, _contentHeight);
	}

	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		const auto r = rect();
		const auto card = r.adjusted(0, 0, -1, -1);
		QPainterPath clip;
		clip.addRoundedRect(QRectF(card), 12, 12);
		p.setClipPath(clip);

		Window::SectionWidget::PaintBackground(
			p,
			_theme.get(),
			size(),
			r);

		auto context = _theme->preparePaintContext(
			_style.get(),
			r,
			r,
			r,
			!window()->isActiveWindow());

		const auto topPad = 12;
		const auto gap = 6;
		const auto drawElement = [&](HistoryView::Element *view, int y) {
			if (!view) {
				return 0;
			}
			const auto h = view->height();
			p.save();
			p.translate(0, y);
			context.outbg = view->hasOutLayout();
			view->draw(p, context);
			if (view->displayFromPhoto()) {
				const auto userpicTop = h - view->marginBottom() - st::msgPhotoSize;
				_fake->paintUserpicLeft(
					p,
					_userpic,
					st::historyPhotoLeft,
					userpicTop,
					width(),
					st::msgPhotoSize);
			}
			p.restore();
			return h;
		};

		auto y = topPad;
		y += drawElement(_inView.get(), y) + gap;
		drawElement(_outView.get(), y);

		p.setClipping(false);
		p.setPen(QPen(st::shadowFg->c, 1));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
		Q_UNUSED(e);
	}

private:
	void rebuildViews() {
		_inView = _inItem->createView(_delegate.get());
		_outView = _outItem->createView(_delegate.get());
		_inView->initDimensions();
		_outView->initDimensions();
		if (width() > 0) {
			relayoutElements(width());
		}
	}

	void relayoutElements(int w) {
		if (!_inView || !_outView || w <= 0) {
			return;
		}
		const auto inH = _inView->resizeGetHeight(w);
		const auto outH = _outView->resizeGetHeight(w);
		const auto nextH = 12 + inH + 6 + outH + 12;
		if (_contentHeight != nextH) {
			_contentHeight = nextH;
			resize(w, nextH);
		}
	}

	const not_null<Main::Session*> _session;
	const not_null<ChannelData*> _fake;
	const not_null<History*> _history;
	const std::shared_ptr<Ui::ChatTheme> _theme;
	std::shared_ptr<Ui::ChatStyle> _style;
	std::unique_ptr<ChatPreviewDelegate> _delegate;
	const bool _isRu = false;
	HistoryItem *_replyToItem = nullptr;
	HistoryItem *_inItem = nullptr;
	HistoryItem *_outItem = nullptr;
	std::unique_ptr<HistoryView::Element> _inView;
	std::unique_ptr<HistoryView::Element> _outView;
	Ui::PeerUserpicView _userpic;
	int _contentHeight = 200;
};

void FillChatAndMedia(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	const auto selfUser = controller->session().user();
	const auto selfName = selfUser->name().trimmed().isEmpty()
		? u"NovaGram"_q
		: selfUser->name().trimmed();
	const auto selfInitial = selfName.left(1).toUpper();

	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Предпросмотр сообщений"_q : u"Message preview"_q));
	const auto chatPreview = container->add(
		object_ptr<RealChatPreview>(container, controller, isRu),
		st::boxRowPadding);
	{
		const auto initR = (OptionBubbleRadius.value() >= 0)
			? std::clamp(OptionBubbleRadius.value(), 0, 20)
			: 16;
		container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				isRu ? u"Скругление углов пузырей"_q : u"Message bubble corner radius"_q,
				st::defaultFlatLabel),
			st::settingsCheckboxPadding);
		auto slider = Settings::MakeSliderWithLabel(
			container, st::settingsScale, st::settingsScaleLabel,
			st::normalFont->spacew * 2, st::settingsScaleLabel.style.font->width("20px"), true);
		const auto sliderWidget = slider.widget.data();
		container->add(std::move(slider.widget), st::settingsBigScalePadding);
		RecordSettingRow(
			sliderWidget,
			isRu ? u"Скругление углов пузырей"_q : u"Message bubble corner radius"_q,
			isRu ? u"Радиус скругления сообщений в чате."_q : u"Corner radius of chat message bubbles."_q,
			u"bubble radius пузырь углы скругление сообщения"_q);
		const auto lbl = slider.label;
		const auto update = [=](int v) { lbl->setText(u"%1px"_q.arg(v)); };
		update(initR);
		slider.slider->setPseudoDiscrete(21, [](int i) { return i; }, initR, [=](int v) {
			update(v);
			OptionBubbleRadius.set(v);
			Novagram::Tags::TouchSettingsTimestamp();
			Core::App().saveSettingsDelayed();
			// Avoid touching window_session_controller.h (447-file rebuild): reset cached corner pixmaps directly.
			const_cast<Ui::ChatStyle*>(controller->chatStyle().get())->apply(
				controller->defaultChatTheme().get());
			controller->widget()->update();
			chatPreview->refresh();
		});
	}

	const auto tailCb = AddToggle(container, isRu, OptionRemoveMessageTail,
		u"Убрать хвост пузыря"_q,
		u"Remove bubble tail"_q,
		u"Делает углы пузырей сообщений симметричными."_q,
		u"Makes message bubble corners symmetrical without tails."_q);
	tailCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, tailCb->lifetime());
	const auto quotesCb = AddToggle(container, isRu, OptionSimpleQuotes,
		u"Простые цитаты и ответы"_q,
		u"Simple quotes & replies"_q,
		u"Упрощает фон блоков цитат и ответов."_q,
		u"Simplifies quote and reply block backgrounds."_q);
	quotesCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, quotesCb->lifetime());
	const auto idCb = AddToggle(container, isRu, OptionShowMessageId,
		u"Показывать ID сообщения"_q,
		u"Show message ID"_q,
		u"Добавляет номер сообщения рядом со временем отправки."_q,
		u"Shows numeric message ID next to the timestamp."_q);
	idCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, idCb->lifetime());
	const auto fwdDateCb = AddToggle(container, isRu, OptionShowForwardDate,
		u"Показывать дату пересылки"_q,
		u"Show forward date"_q,
		u"Отображает дату оригинального сообщения в заголовке пересылки."_q,
		u"Displays original message date in the forward header."_q);
	fwdDateCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, fwdDateCb->lifetime());
	const auto fwdCb = AddToggle(container, isRu, OptionShowForwardsCount,
		u"Число пересылок сообщений"_q,
		u"Message forwards count"_q,
		u"Отображает счётчик репостов рядом с просмотрами."_q,
		u"Displays forward count next to message views."_q);
	fwdCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, fwdCb->lifetime());
	const auto serviceTimeCb = AddToggle(container, isRu, OptionShowServiceTime,
		u"Время у сервисных сообщений"_q,
		u"Time on service messages"_q,
		u"Показывает время у уведомлений о входе, закрепах и звонках."_q,
		u"Shows time on join, pin, and call service messages."_q);
	serviceTimeCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, serviceTimeCb->lifetime());
	const auto reactCb = AddToggle(container, isRu, OptionHideReactions,
		u"Скрыть реакции"_q,
		u"Hide reactions"_q,
		u"Не отображать панель реакций под сообщениями."_q,
		u"Hides reaction pills below messages."_q);
	reactCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, reactCb->lifetime());
	const auto shareCb = AddToggle(container, isRu, OptionHideShareButton,
		u"Скрыть кнопку «Поделиться»"_q,
		u"Hide share button"_q,
		u"Убирает быструю кнопку пересылки справа от постов."_q,
		u"Hides the quick forward button beside channel posts."_q);
	shareCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, shareCb->lifetime());
	const auto ownAvCb = AddToggle(container, isRu, OptionShowOwnAvatarInGroups,
		u"Свой аватар в группах"_q,
		u"Show own avatar in groups"_q,
		u"Отображает ваш аватар рядом с исходящими сообщениями в группах."_q,
		u"Shows your avatar beside your outgoing messages in groups."_q);
	ownAvCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, ownAvCb->lifetime());
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Аватары и список чатов"_q : u"Avatars & chat list"_q));
	const auto avatarPreview = container->add(
		object_ptr<Ui::FixedHeightWidget>(container, 86),
		st::boxRowPadding);
	Window::Theme::Background()->updates(
	) | rpl::on_next([=] {
		avatarPreview->update();
	}, avatarPreview->lifetime());
	avatarPreview->paintRequest() | rpl::on_next([=] {
		QPainter p(avatarPreview);
		PainterHighQualityEnabler hq(p);
		const auto r = avatarPreview->rect();
		const auto card = r.adjusted(0, 0, -1, -1);
		QPainterPath clip;
		clip.addRoundedRect(QRectF(card), 12, 12);
		p.setClipPath(clip);
		p.setPen(QPen(st::shadowFg->c, 1));
		p.setBrush(st::dialogsBg);
		p.drawRoundedRect(card, 12, 12);

		const auto avatarPct = std::clamp(OptionAvatarRadius.value(), 0, 100);
		const auto avRect = QRect(14, (r.height() - 54) / 2, 54, 54);
		const auto avR = (avRect.width() / 2.0) * (avatarPct / 100.0);
		p.setPen(Qt::NoPen);
		p.setBrush(st::activeButtonBg);
		if (avatarPct >= 100) {
			p.drawEllipse(avRect);
		} else {
			p.drawRoundedRect(avRect, avR, avR);
		}
		p.setPen(st::activeButtonFg->c);
		p.setFont(st::semiboldFont);
		p.drawText(avRect, Qt::AlignCenter, selfInitial);

		// Online / recent online dot.
		p.setPen(Qt::NoPen);
		p.setBrush(st::dialogsBg);
		p.drawEllipse(avRect.right() - 13, avRect.bottom() - 13, 14, 14);
		p.setBrush(OptionRecentOnlineDots.value()
			? RecentOnlineDotColor(st::dialogsOnlineBadgeFg->c, st::dialogsBg->c)
			: st::dialogsOnlineBadgeFg->c);
		p.drawEllipse(avRect.right() - 11, avRect.bottom() - 11, 10, 10);

		const auto textLeft = avRect.right() + 14;
		const auto nameWidth = std::max(1, r.width() - textLeft - 74);
		p.setPen(st::dialogsNameFg->c);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(textLeft, avRect.top() + 4, nameWidth, 20),
			Qt::AlignLeft | Qt::AlignVCenter,
			st::semiboldFont->elided(selfName, nameWidth));

		p.setPen(st::dialogsDateFg->c);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(r.width() - 68, avRect.top() + 5, 54, 18),
			Qt::AlignRight | Qt::AlignVCenter,
			u"15:12"_q);

		const auto messageWidth = std::max(1, r.width() - textLeft - 54);
		p.setPen(st::dialogsTextFg->c);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(textLeft, avRect.top() + 29, messageWidth, 18),
			Qt::AlignLeft | Qt::AlignVCenter,
			st::normalFont->elided(
				isRu ? u"Привет! Как дела?"_q : u"Hey! How are you?"_q,
				messageWidth));

		const auto badgeRect = QRect(r.width() - 40, avRect.top() + 29, 26, 20);
		p.setPen(Qt::NoPen);
		p.setBrush(st::dialogsUnreadBg);
		p.drawRoundedRect(badgeRect, 10, 10);
		p.setPen(st::dialogsUnreadFg->c);
		p.setFont(st::semiboldFont);
		p.drawText(badgeRect, Qt::AlignCenter, u"3"_q);
	}, avatarPreview->lifetime());

	{
		const auto initAv = std::clamp(OptionAvatarRadius.value(), 0, 100);
		container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				isRu ? u"Скругление аватаров"_q : u"Avatar corner radius"_q,
				st::defaultFlatLabel),
			st::settingsCheckboxPadding);
		auto slider = Settings::MakeSliderWithLabel(
			container, st::settingsScale, st::settingsScaleLabel,
			st::normalFont->spacew * 2, st::settingsScaleLabel.style.font->width("100%"), true);
		const auto sliderWidget = slider.widget.data();
		container->add(std::move(slider.widget), st::settingsBigScalePadding);
		RecordSettingRow(
			sliderWidget,
			isRu ? u"Скругление аватаров"_q : u"Avatar corner radius"_q,
			isRu ? u"0%: квадрат, 100%: круг."_q : u"0%: square, 100%: circle."_q,
			u"avatar radius аватар скругление форма"_q);
		const auto lbl = slider.label;
		const auto update = [=](int v) { lbl->setText(u"%1%"_q.arg(v)); };
		update(initAv);
		slider.slider->setPseudoDiscrete(101, [](int i) { return i; }, initAv, [=](int v) {
			update(v);
			OptionAvatarRadius.set(v);
			Novagram::Tags::TouchSettingsTimestamp();
			Core::App().saveSettingsDelayed();
			avatarPreview->update();
			chatPreview->refresh();
		});
	}

	AddToggle(container, isRu, OptionDisableVideoAvatars,
		u"Отключить видео-аватары"_q,
		u"Disable video avatars"_q,
		u"Статичный кадр вместо анимации."_q,
		u"Static frame instead of animation."_q);
	AddToggle(container, isRu, OptionHideOnlineCounter,
		u"Скрыть счётчик онлайна в группах"_q,
		u"Hide online counter in groups"_q,
		u"Показывает только общее число участников без «в сети»."_q,
		u"Shows only total member count without online count."_q);
	AddToggle(container, isRu, OptionHideSimilarChannels,
		u"Скрыть похожие каналы"_q,
		u"Hide similar channels"_q,
		u"Убирает рекомендации похожих каналов внизу ленты."_q,
		u"Hides recommended similar channels."_q);
	AddToggle(container, isRu, OptionHideBlockedMessages,
		u"Скрыть сообщения заблокированных"_q,
		u"Hide blocked users' messages"_q,
		u"Убирает сообщения от заблокированных пользователей в группах."_q,
		u"Hides messages from blocked users in groups."_q);
	AddToggle(container, isRu, OptionHideSavedTags,
		u"Скрыть теги в «Избранном»"_q,
		u"Hide tags in Saved Messages"_q,
		u"Убирает панель тегов-реакций вверху «Избранного»."_q,
		u"Hides the reaction tags bar in Saved Messages."_q);
	AddToggle(container, isRu, OptionDisableStories,
		u"Отключить истории"_q,
		u"Disable stories"_q,
		u"Скрывает ленту, обводки аватаров и кнопки историй."_q,
		u"Hides the stories bar, rings and profile buttons."_q);
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Поле ввода и кнопки"_q : u"Input bar & buttons"_q));
	const auto sendAsCb = AddToggle(container, isRu, OptionHideSendAsButton,
		u"Скрыть «Отправить как»"_q,
		u"Hide Send As button"_q,
		u"Убирает переключатель профиля/канала в поле ввода."_q,
		u"Hides the Send As peer selector in the compose bar."_q);
	sendAsCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, sendAsCb->lifetime());
	const auto giftCb = AddToggle(container, isRu, OptionHideSendGiftButton,
		u"Скрыть кнопку подарка"_q,
		u"Hide Send Gift button"_q,
		u"Убирает иконку отправки подарка из строки ввода."_q,
		u"Hides the Send Gift icon in the compose bar."_q);
	giftCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, giftCb->lifetime());
	const auto aiCb = AddBaseToggle(container, isRu, Ui::kOptionHideAiButton,
		u"Скрыть кнопки и функции ИИ"_q,
		u"Hide AI buttons & features"_q,
		u"Убирает кнопку ИИ, действия с текстом и стили."_q,
		u"Hides AI compose buttons, text actions and styles."_q);
	aiCb->checkedChanges() | rpl::on_next([=](bool) {
		chatPreview->refresh();
	}, aiCb->lifetime());
	AddToggle(container, isRu, OptionAddCommaAfterMention,
		u"Запятая после @упоминания"_q,
		u"Comma after @mention"_q,
		u"Добавляет запятую при выборе @username из подсказки."_q,
		u"Adds a comma after picking @username from autocomplete."_q);
	AddToggle(container, isRu, OptionSendLinksWithoutPreview,
		u"Ссылки без предпросмотра"_q,
		u"Links without preview"_q,
		u"Не добавляет превью ссылок при отправке."_q,
		u"Disables link previews on sent messages."_q);
	AddToggle(container, isRu, OptionShareWithoutSound,
		u"Делиться без звука"_q,
		u"Share without sound"_q,
		u"Пересылает сообщения через окно «Поделиться» тихо по умолчанию."_q,
		u"Forwards messages silently by default when sharing."_q);
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Сообщения и поведение"_q : u"Messages & behavior"_q));
	AddToggle(container, isRu, OptionShowPollVotes,
		u"Голоса в опросах до ответа"_q,
		u"Poll results before voting"_q,
		u"Показывает результаты до выбора ответа."_q,
		u"Shows poll results before you vote."_q);
	AddToggle(container, isRu, OptionRevealSpoilersImmediately,
		u"Раскрывать спойлеры сразу"_q,
		u"Reveal spoilers immediately"_q,
		u"Открывает текстовые и медиа-спойлеры."_q,
		u"Reveals text and media spoilers."_q);
	AddToggle(container, isRu, OptionDisableQuickReaction,
		u"Отключить быструю реакцию"_q,
		u"Disable quick reaction"_q,
		u"Отключает постановку реакции по двойному клику на сообщение."_q,
		u"Disables double-click quick reaction on messages."_q);
	AddToggle(container, isRu, OptionHideStickerTime,
		u"Скрыть время на стикерах"_q,
		u"Hide time on stickers"_q,
		u"Прячет плашку времени под стикерами и видеостикерами."_q,
		u"Hides the timestamp pill under stickers."_q);
	AddToggle(container, isRu, OptionDisableGreetingSticker,
		u"Скрыть стикер-приветствие"_q,
		u"Hide greeting sticker"_q,
		u"Не показывать стикер «Помахать рукой» в пустых чатах."_q,
		u"Hides the greeting sticker in empty chats."_q);
	AddToggle(container, isRu, OptionDisableChannelWallpapers,
		u"Отключить обои каналов"_q,
		u"Disable channel wallpapers"_q,
		u"Не показывает фоны, заданные каналом."_q,
		u"Ignores backgrounds set by channels."_q);
	AddToggle(container, isRu,
		base::options::lookup<bool>(ChatHelpers::kOptionUnlimitedRecentStickers),
		u"Безлимит недавних стикеров"_q,
		u"Unlimited recent stickers"_q,
		u"Снимает ограничение в 20 недавно использованных стикеров."_q,
		u"Removes the 20-sticker cap on recent stickers."_q);

	AddToggle(container, isRu, OptionQuickRepeat,
		u"Быстрый повтор сообщений"_q,
		u"Quick repeat message"_q,
		u"Добавляет пункт «Повторить» в меню сообщения."_q,
		u"Adds Repeat to the message menu."_q);
	AddToggle(container, isRu, OptionGoToFirstMessage,
		u"«К первому сообщению» в меню"_q,
		u"Go to first message"_q,
		u"Добавляет быстрый переход к началу истории чата."_q,
		u"Adds a Go to first message action to chat menus."_q);
	AddToggle(container, isRu, OptionOpenAsJson,
		u"Открыть как JSON"_q,
		u"Open as JSON"_q,
		u"Просмотр сырых данных сообщения в меню."_q,
		u"Raw message JSON viewer in the context menu."_q);
	const auto addMarkButton = [&](bool edited) {
		const auto current = edited
			? OptionEditedMark.value()
			: OptionDeletedMark.value();
		const auto baseTitle = edited
			? (isRu ? u"Метка изменённого"_q : u"Edited mark"_q)
			: (isRu ? u"Метка удалённого"_q : u"Deleted mark"_q);
		const auto title = baseTitle
			+ (current.isEmpty()
				? (isRu ? u": по умолчанию"_q : u": default"_q)
				: (u": "_q + current));
		const auto button = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(title),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			button,
			baseTitle,
			edited
				? (isRu ? u"Текст или иконка для изменённых сообщений."_q : u"Text or icon shown on edited messages."_q)
				: (isRu ? u"Текст или иконка для удалённых сообщений."_q : u"Text or icon shown on deleted messages."_q),
			edited
				? u"edited mark метка изменённого правки"_q
				: u"deleted mark метка удалённого удалённые"_q);
		button->setClickedCallback([=] {
			controller->uiShow()->showBox(Box<MarksBox>(controller, edited));
		});
	};
	addMarkButton(true);
	addMarkButton(false);
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Голос и расшифровка (STT)"_q : u"Voice & transcription (STT)"_q));
	AddToggle(container, isRu, OptionShowVoiceFileSize,
		u"Размер голосовых сообщений"_q,
		u"Voice message file size"_q,
		u"Дописывает размер файла рядом с длительностью голосового."_q,
		u"Appends file size next to voice message duration."_q);
	AddToggle(container, isRu, OptionSkipOwnVoiceAutoplay,
		u"Пропускать свои голосовые"_q,
		u"Skip own voice on autoplay"_q);
	{
		const auto filterLabel = [=](int m) {
			const QString prefix = isRu ? u"Фильтр голоса: "_q : u"Voice filter: "_q;
			return prefix + Novagram::VoiceFilter::ModeName(m, isRu);
		};
		auto fStream = std::make_shared<rpl::event_stream<QString>>();
		auto fMenu = std::make_shared<base::unique_qptr<Ui::PopupMenu>>();
		const auto fTitle = filterLabel(Novagram::VoiceFilter::ActiveMode());
		const auto fBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(fTitle)
					| rpl::then(fStream->events()),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			fBtn,
			isRu ? u"Фильтр голоса"_q : u"Voice filter"_q,
			isRu ? u"Фильтр голоса для следующей записи."_q : u"Voice effect for newly recorded voice messages."_q,
			u"voice filter фильтр голоса эффект вокал"_q);
		fBtn->setClickedCallback([=] {
			Novagram::VoiceFilter::ShowPopupMenu(fBtn, *fMenu, [=](int m) {
				fStream->fire(filterLabel(m));
			});
		});
	}
	{
		const auto modeLabel = [=](int m) {
			const QString prefix = isRu ? u"Расшифровка (STT): "_q : u"Voice STT: "_q;
			switch (m) {
			case 1: return prefix + (isRu ? u"Оффлайн"_q : u"Offline"_q);
			case 2: return prefix + (isRu ? u"Онлайн (Whisper)"_q : u"Online (Whisper)"_q);
			default: return prefix + (isRu ? u"Авто (Telegram)"_q : u"Auto (Telegram)"_q);
			}
		};
		auto stream = std::make_shared<rpl::event_stream<QString>>();
		const auto title = modeLabel(OptionVoiceTranscribeMode.value());
		const auto btn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(title)
					| rpl::then(stream->events()),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			btn,
			isRu ? u"Расшифровка голосовых (STT)"_q : u"Voice transcription (STT)"_q,
			isRu ? u"Режим расшифровки голосовых сообщений."_q : u"Voice message transcription mode."_q,
			u"stt whisper расшифровка голосовых транскрибация voice transcribe авто оффлайн онлайн"_q);
		btn->setClickedCallback([=] {
			const auto next = (OptionVoiceTranscribeMode.value() + 1) % 3;
			OptionVoiceTranscribeMode.set(next);
			Novagram::Tags::TouchSettingsTimestamp();
			Core::App().saveSettingsDelayed();
			stream->fire(modeLabel(next));
		});
	}
	{
		const auto editOption = [=](
				const QString &title,
				base::options::option<QString> &opt,
				const QString &placeholder) {
			ShowTextPromptBox(controller, title, placeholder, opt.value(), [=, &opt](QString val) {
				opt.set(val);
				Novagram::Tags::TouchSettingsTimestamp();
				Core::App().saveSettingsDelayed();
			});
		};
		const auto urlBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"URL API расшифровки (Whisper)"_q : u"STT API URL (Whisper)"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			urlBtn,
			isRu ? u"URL API расшифровки"_q : u"STT API URL"_q,
			isRu ? u"Адрес API расшифровки (по умолчанию Groq Whisper)."_q : u"Transcription API endpoint (Groq Whisper by default)."_q,
			u"stt api url whisper groq расшифровка транскрибация"_q);
		urlBtn->setClickedCallback([=] {
			editOption(isRu ? u"URL API расшифровки"_q : u"STT API URL"_q, OptionSttApiUrl, u"https://api.groq.com/openai/v1/audio/transcriptions"_q);
		});
		const auto keyBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Ключ API расшифровки"_q : u"STT API key"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			keyBtn,
			isRu ? u"Ключ API расшифровки"_q : u"STT API key"_q,
			isRu ? u"Ключ доступа к API расшифровки голосовых."_q : u"API key for the speech transcription endpoint."_q,
			u"stt api key ключ groq whisper расшифровка"_q);
		keyBtn->setClickedCallback([=] {
			editOption(isRu ? u"Ключ API расшифровки"_q : u"STT API key"_q, OptionSttApiKey, u"gsk_... / sk-..."_q);
		});
		const auto modelBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Модель STT"_q : u"STT model"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			modelBtn,
			isRu ? u"Модель STT"_q : u"STT model"_q,
			isRu ? u"Модель Whisper для расшифровки."_q : u"Whisper model used for transcription."_q,
			u"stt model модель whisper расшифровка"_q);
		modelBtn->setClickedCallback([=] {
			editOption(isRu ? u"Модель STT"_q : u"STT model"_q, OptionSttModel, u"whisper-large-v3-turbo"_q);
		});
	}
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Перевод сообщений"_q : u"Translation"_q));
	AddToggle(container, isRu, OptionLocalTranslate,
		u"Локальный перевод сообщений"_q,
		u"Local translation"_q,
		u"Перевод через контекстное меню без Premium."_q,
		u"Message translation in the context menu without Premium."_q);
	{
		const auto provLabel = [=](int p) {
			const QString prefix = isRu ? u"Провайдер перевода: "_q : u"Translator: "_q;
			switch (p) {
			case 1: return prefix + u"DeepL"_q;
			case 2: return prefix + (isRu ? u"ИИ (LLM)"_q : u"AI (LLM)"_q);
			default: return prefix + u"Google"_q;
			}
		};
		auto pStream = std::make_shared<rpl::event_stream<QString>>();
		const auto pTitle = provLabel(OptionTranslateProvider.value());
		const auto pBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(pTitle)
				| rpl::then(pStream->events()),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			pBtn,
			isRu ? u"Провайдер перевода"_q : u"Translator provider"_q,
			isRu ? u"Google, DeepL или LLM."_q : u"Google, DeepL or LLM."_q,
			u"translate translator перевод провайдер google deepl llm"_q);
		pBtn->setClickedCallback([=] {
			const auto next = (OptionTranslateProvider.value() + 1) % 3;
			OptionTranslateProvider.set(next);
			Novagram::Tags::TouchSettingsTimestamp();
			Core::App().saveSettingsDelayed();
			pStream->fire(provLabel(next));
		});

		const auto editTrField = [=](
				const QString &title,
				base::options::option<QString> &opt,
				const QString &placeholder) {
			ShowTextPromptBox(controller, title, placeholder, opt.value(), [=, &opt](QString val) {
				opt.set(val);
				Novagram::Tags::TouchSettingsTimestamp();
				Core::App().saveSettingsDelayed();
			});
		};
		const auto langBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Язык перевода"_q : u"Target language"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			langBtn,
			isRu ? u"Язык перевода"_q : u"Target language"_q,
			isRu ? u"Код целевого языка (ru, en, uk, de)."_q : u"Target language code (ru, en, uk, de)."_q,
			u"translate язык перевод language"_q);
		langBtn->setClickedCallback([=] {
			editTrField(isRu ? u"Язык перевода"_q : u"Target language"_q, OptionTranslateTargetLang, u"ru"_q);
		});
		const auto urlBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"URL API перевода"_q : u"Translate API URL"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			urlBtn,
			isRu ? u"URL API перевода"_q : u"Translate API URL"_q,
			isRu ? u"Адрес API DeepL или LLM."_q : u"API endpoint for DeepL or LLM."_q,
			u"translate api url перевод deepl llm gpt"_q);
		urlBtn->setClickedCallback([=] {
			editTrField(isRu ? u"URL API перевода"_q : u"Translate API URL"_q, OptionTranslateApiUrl, u"https://api.openai.com/v1/chat/completions"_q);
		});
		const auto keyBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Ключ API перевода"_q : u"Translate API key"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			keyBtn,
			isRu ? u"Ключ API перевода"_q : u"Translate API key"_q,
			isRu ? u"Ключ API переводчика."_q : u"API key for the translation provider."_q,
			u"translate api key ключ перевод deepl llm"_q);
		keyBtn->setClickedCallback([=] {
			editTrField(isRu ? u"Ключ API перевода"_q : u"Translate API key"_q, OptionTranslateApiKey, u"sk-... / DeepL key"_q);
		});
		const auto modelBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Модель перевода (LLM)"_q : u"Translate model (LLM)"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			modelBtn,
			isRu ? u"Модель перевода (LLM)"_q : u"Translate model (LLM)"_q,
			isRu ? u"Модель LLM для перевода."_q : u"LLM model used for translation."_q,
			u"translate model модель перевод llm"_q);
		modelBtn->setClickedCallback([=] {
			editTrField(isRu ? u"Модель перевода"_q : u"Translate model"_q, OptionTranslateModel, u"gpt-4o-mini"_q);
		});
		const auto promptBtn = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Промпт перевода ({lang})"_q : u"Translation prompt ({lang})"_q),
			st::settingsButtonNoIcon));
		RecordSettingRow(
			promptBtn,
			isRu ? u"Промпт перевода"_q : u"Translation prompt"_q,
			isRu ? u"Системный промпт для LLM."_q : u"System prompt for LLM translation."_q,
			u"translate prompt промпт перевод ии llm"_q);
		promptBtn->setClickedCallback([=] {
			editTrField(isRu ? u"Промпт перевода"_q : u"Translation prompt"_q, OptionTranslatePrompt, u"Translate into {lang}."_q);
		});
	}
}

void FillPrivacyAndFilters(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	const auto window = &controller->window();

	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Скриншоты и защита"_q : u"Screenshots & protection"_q));

	const auto screenshotTitle = isRu ? u"Режим скриншотов"_q : u"Screenshot mode"_q;
	const auto screenshotMode = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			screenshotTitle,
			Novagram::Privacy::IsScreenshotMode(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	RecordSettingRow(
		screenshotMode,
		screenshotTitle,
		isRu ? u"Маскирует чувствительные данные на экране."_q : u"Masks sensitive content on screen."_q,
		u"screenshot режим скриншотов приватность маскировка"_q);
	screenshotMode->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		Novagram::Privacy::SetScreenshotMode(checked);
		window->widget()->update();
	}, screenshotMode->lifetime());
	AddDescription(container, isRu
		? u"Маскирует чувствительные данные на экране."_q
		: u"Masks sensitive content on screen."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Безопасность и подтверждения"_q : u"Safety & Confirmations"_q));

	AddToggle(container, isRu, OptionConfirmCalls,
		u"Подтверждение звонков"_q,
		u"Confirm outgoing calls"_q);
	AddToggle(container, isRu, OptionConfirmSticker,
		u"Подтверждение стикеров"_q,
		u"Confirm stickers"_q);
	AddToggle(container, isRu, OptionConfirmGif,
		u"Подтверждение GIF"_q,
		u"Confirm GIFs"_q);
	AddToggle(container, isRu, OptionAnonymizeFilenames,
		u"Обезличивать имена файлов"_q,
		u"Anonymize filenames"_q,
		u"Заменяет имена отправляемых файлов на случайные."_q,
		u"Replaces outgoing file names with random IDs."_q);
	AddToggle(container, isRu, OptionStripExifOnSend,
		u"Удалять EXIF и GPS из фото"_q,
		u"Strip EXIF and GPS from photos"_q,
		u"Перекодирует фото при отправке, стирая метаданные камеры."_q,
		u"Re-encodes sent photos to strip camera metadata and GPS."_q);
	AddToggle(container, isRu, OptionBlockBotWebApps,
		u"Блокировать Mini Apps ботов"_q,
		u"Block Bot Mini Apps"_q,
		u"Запрещает автозапуск веб-приложений от ботов."_q,
		u"Blocks opening bot Mini Apps."_q);
	AddToggle(container, isRu, OptionBlockBotHtmlWidgets,
		u"Блокировать Web-виджеты ботов"_q,
		u"Block Bot HTML Widgets"_q,
		u"Отключает встроенные HTML-виджеты ботов."_q,
		u"Disables embedded bot HTML widgets."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Фильтры сообщений"_q : u"Message filters"_q));

	const auto cbEn = AddToggle(container, isRu, OptionFiltersEnabled,
		u"Скрывать сообщения по шаблонам"_q,
		u"Hide messages by pattern"_q,
		u"Скрывает сообщения, совпадающие со списком слов или regex."_q,
		u"Hides messages matching your word or regex list."_q);
	const auto cbChats = AddToggle(container, isRu, OptionFiltersInChats,
		u"Применять и в группах"_q,
		u"Apply in groups too"_q);
	const auto cbCase = AddToggle(container, isRu, OptionFiltersCaseInsensitive,
		u"Не учитывать регистр"_q,
		u"Ignore case"_q);
	for (auto *cb : { cbEn, cbChats, cbCase }) {
		cb->checkedChanges() | rpl::on_next([](bool) {
			Novagram::Filters::Rebuild();
		}, cb->lifetime());
	}

	const auto count = Novagram::Filters::PatternsCount();
	const auto filtersTitle = isRu ? u"Шаблоны фильтрации"_q : u"Filter patterns"_q;
	const auto editFilters = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Шаблоны (%1)"_q.arg(count) : u"Patterns (%1)"_q.arg(count)),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		editFilters,
		filtersTitle,
		isRu ? u"Список слов и регулярных выражений для скрытия сообщений."_q : u"Words and regular expressions for hiding messages."_q,
		u"filters шаблоны фильтр regex слова сообщения"_q);
	editFilters->setClickedCallback([=] {
		Novagram::Filters::ShowPatternsBox(controller);
	});
}

struct ThemeChoice {
	QString id;
	QString title;
	QString desc;
	QColor bg;
	QColor panel;
	QColor inBubble;
	QColor outBubble;
	QColor accent;
	QColor fg;
	QColor sub;
};

class ThemeCard final : public Ui::RippleButton {
public:
	ThemeCard(QWidget *parent, ThemeChoice choice, Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _choice(std::move(choice)) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	void setSelected(bool selected) {
		if (_selected != selected) {
			_selected = selected;
			update();
		}
	}
	[[nodiscard]] const QString &id() const {
		return _choice.id;
	}
	QString accessibilityName() override {
		return _choice.title;
	}

protected:
	int resizeGetHeight(int) override {
		return 96;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		auto card = st::windowBgOver->c;
		card.setAlpha(_selected ? 215 : (over ? 235 : 130));
		p.setPen(Qt::NoPen);
		p.setBrush(card);
		p.drawRoundedRect(r, 12, 12);
		if (_selected) {
			p.setPen(QPen(st::windowBgActive->c, 1.8));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 11, 11);
		}
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(r), 12, 12);
		p.setClipPath(clip);
		paintRipple(p, 0, 0);
		p.restore();

		// Miniature chat preview.
		const auto preview = QRect(14, (height() - 60) / 2, 76, 60);
		p.setPen(Qt::NoPen);
		p.setBrush(_choice.bg);
		p.drawRoundedRect(preview, 10, 10);
		p.setBrush(_choice.panel);
		p.drawRoundedRect(
			QRect(preview.left() + 8, preview.top() + 7, preview.width() - 16, 5),
			2.5,
			2.5);
		p.setBrush(_choice.inBubble);
		p.drawRoundedRect(
			QRect(preview.left() + 8, preview.top() + 19, 32, 12),
			5,
			5);
		p.setBrush(_choice.outBubble);
		p.drawRoundedRect(
			QRect(preview.left() + 35, preview.top() + 35, 33, 12),
			5,
			5);
		p.setBrush(_choice.accent);
		p.drawEllipse(
			QRect(preview.right() - 17, preview.top() + 6, 9, 9));
		p.setPen(QPen(st::shadowFg->c, 1));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(
			QRectF(preview).adjusted(0.5, 0.5, -0.5, -0.5),
			10,
			10);

		const auto checkSize = 22;
		const auto textLeft = preview.right() + 14;
		const auto textWidth = std::max(
			1,
			width() - textLeft - 16 - checkSize - 10);
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(textLeft, preview.top() + 4, textWidth, 20),
			Qt::AlignLeft | Qt::AlignVCenter,
			st::semiboldFont->elided(_choice.title, textWidth));
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(textLeft, preview.top() + 27, textWidth, 32),
			Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
			_choice.desc);

		const auto badge = QRect(
			width() - 16 - checkSize,
			height() / 2 - checkSize / 2,
			checkSize,
			checkSize);
		if (_selected) {
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgActive);
			p.drawEllipse(badge);
			QPen check(st::activeButtonFg->c, 1.8);
			check.setCapStyle(Qt::RoundCap);
			check.setJoinStyle(Qt::RoundJoin);
			p.setPen(check);
			const auto cx = badge.center().x();
			const auto cy = badge.center().y();
			p.drawLine(QPointF(cx - 4, cy), QPointF(cx - 1, cy + 3));
			p.drawLine(QPointF(cx - 1, cy + 3), QPointF(cx + 5, cy - 4));
		} else {
			p.setPen(QPen(st::windowSubTextFg->c, 1.2));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(badge.adjusted(2, 2, -2, -2));
		}
		Q_UNUSED(e);
	}

private:
	ThemeChoice _choice;
	bool _selected = false;
};

class ThemeGallery final : public Ui::RpWidget {
public:
	ThemeGallery(
		QWidget *parent,
		std::vector<ThemeChoice> choices,
		Fn<void(const QString &)> onClick,
		Fn<QString()> currentId)
	: Ui::RpWidget(parent)
	, _choices(std::move(choices))
	, _onClick(std::move(onClick))
	, _currentId(std::move(currentId)) {
		for (const auto &choice : _choices) {
			const auto id = choice.id;
			const auto card = Ui::CreateChild<ThemeCard>(
				this,
				choice,
				[=] { _onClick(id); });
			card->show();
			_cards.push_back(card);
		}
	}
	void refresh() {
		const auto current = _currentId();
		for (auto *card : _cards) {
			card->setSelected(card->id() == current);
		}
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto columns = (newWidth >= 440) ? 2 : 1;
		const auto gap = 10;
		const auto cardHeight = 96;
		const auto cardWidth = std::max(
			1,
			(newWidth - gap * (columns - 1)) / columns);
		for (auto i = 0; i != int(_cards.size()); ++i) {
			const auto row = i / columns;
			const auto col = i % columns;
			_cards[i]->setGeometry(
				col * (cardWidth + gap),
				row * (cardHeight + gap),
				cardWidth,
				cardHeight);
		}
		const auto count = int(_cards.size());
		const auto rows = count ? ((count + columns - 1) / columns) : 0;
		return rows ? (rows * cardHeight + (rows - 1) * gap) : 0;
	}

private:
	std::vector<ThemeChoice> _choices;
	Fn<void(const QString &)> _onClick;
	Fn<QString()> _currentId;
	std::vector<ThemeCard*> _cards;
};

void FillThemes(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	const auto window = &controller->window();

	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Системная тема"_q : u"System theme"_q));

	Ui::Checkbox *end4TogglePtr = nullptr;
	Ui::Checkbox *noctaliaTogglePtr = nullptr;
	if (Novagram::End4Available()) {
		const auto end4Title = isRu ? u"Системная тема (End4 / Quickshell)"_q : u"System theme (End4 / Quickshell)"_q;
		const auto end4Toggle = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				end4Title,
				Novagram::End4SyncEnabled(),
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		end4TogglePtr = end4Toggle;
		RecordSettingRow(
			end4Toggle,
			end4Title,
			isRu ? u"Автоматически подхватывает цвета из End4 / Quickshell."_q : u"Syncs palette live from End4 / Quickshell."_q,
			u"end4 quickshell system theme системная тема синхронизация"_q);
		end4Toggle->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Novagram::SetEnd4SyncEnabled(checked);
			if (checked) {
				if (noctaliaTogglePtr) {
					noctaliaTogglePtr->setChecked(
						false,
						Ui::Checkbox::NotifyAboutChange::DontNotify);
				}
				Novagram::GenerateAndApplyEnd4Theme();
			} else if (Window::Theme::IsNightMode()) {
				Window::Theme::ApplyDefaultWithPath(Window::Theme::NightThemePath());
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ApplyDefaultWithPath(u":/gui/day-blue.tdesktop-theme"_q);
				Window::Theme::KeepApplied();
			}
		}, end4Toggle->lifetime());
		AddDescription(container, isRu
			? u"Автоматически подхватывает цвета из End4 / Quickshell (~/.local/state/quickshell/user/generated/colors.json)."_q
			: u"Syncs palette live from End4 / Quickshell (~/.local/state/quickshell/user/generated/colors.json)."_q);

		const auto refreshSys = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(isRu ? u"Применить системную тему сейчас"_q : u"Apply system theme now"_q),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			refreshSys,
			isRu ? u"Применить системную тему сейчас"_q : u"Apply system theme now"_q,
			isRu ? u"Перегенерировать и сразу применить тему из палитры End4 / Quickshell."_q : u"Regenerate and apply the theme from the End4 / Quickshell palette."_q,
			u"system theme системная тема применить end4 quickshell"_q);
		refreshSys->setClickedCallback([=] {
			const auto ok = Novagram::GenerateAndApplyEnd4Theme();
			Ui::Toast::Show(ok
				? (isRu ? u"Системная тема применена"_q : u"System theme applied"_q)
				: (isRu ? u"Не удалось прочитать палитру"_q : u"Failed to read palette"_q));
		});
	} else {
		AddDescription(container, isRu
			? u"Палитра End4 / Quickshell не найдена (colors.json)."_q
			: u"End4 / Quickshell palette not found (colors.json)."_q);
	}

	if (Novagram::NoctaliaAvailable()) {
		const auto noctaliaTitle = isRu
			? u"Системная тема (Noctalia Shell)"_q
			: u"System theme (Noctalia Shell)"_q;
		const auto noctaliaToggle = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				noctaliaTitle,
				Novagram::NoctaliaSyncEnabled(),
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		noctaliaTogglePtr = noctaliaToggle;
		RecordSettingRow(
			noctaliaToggle,
			noctaliaTitle,
			isRu
				? u"Подхватывает палитру Noctalia Shell из GTK colors.css."_q
				: u"Syncs the Noctalia Shell GTK colors.css palette."_q,
			u"noctalia niri системная тема синхронизация интеграция"_q);
		noctaliaToggle->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Novagram::SetNoctaliaSyncEnabled(checked);
			if (checked) {
				if (end4TogglePtr) {
					end4TogglePtr->setChecked(
						false,
						Ui::Checkbox::NotifyAboutChange::DontNotify);
				}
				Novagram::GenerateAndApplyNoctaliaTheme();
			} else if (Window::Theme::IsNightMode()) {
				Window::Theme::ApplyDefaultWithPath(Window::Theme::NightThemePath());
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ApplyDefaultWithPath(u":/gui/day-blue.tdesktop-theme"_q);
				Window::Theme::KeepApplied();
			}
		}, noctaliaToggle->lifetime());
		AddDescription(container, isRu
			? u"Читает ~/.config/gtk-4.0/colors.css и следит за изменениями."_q
			: u"Reads ~/.config/gtk-4.0/colors.css and watches for changes."_q);
		const auto refreshNoctalia = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(isRu ? u"Применить тему Noctalia сейчас"_q : u"Apply Noctalia theme now"_q),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			refreshNoctalia,
			isRu ? u"Применить тему Noctalia сейчас"_q : u"Apply Noctalia theme now"_q,
			isRu ? u"Перегенерировать и применить тему из палитры Noctalia Shell."_q : u"Regenerate and apply the theme from the Noctalia Shell palette."_q,
			u"noctalia niri тема применить сейчас системная"_q);
		refreshNoctalia->setClickedCallback([=] {
			const auto ok = Novagram::GenerateAndApplyNoctaliaTheme();
			Ui::Toast::Show(ok
				? (isRu ? u"Тема Noctalia применена"_q : u"Noctalia theme applied"_q)
				: (isRu ? u"Не удалось прочитать палитру Noctalia"_q : u"Failed to read the Noctalia palette"_q));
		});
	} else {
		AddDescription(container, isRu
			? u"Палитра Noctalia Shell не найдена (~/.config/gtk-4.0/colors.css)."_q
			: u"Noctalia Shell palette not found (~/.config/gtk-4.0/colors.css)."_q);
	}
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Встроенные темы NovaGram"_q : u"Built-in NovaGram themes"_q));

	const auto nightPath = Novagram::NightThemePath();
	const auto blackGreenPath = Novagram::BlackGreenThemePath();
	const auto forkPath = [](const QString &id) {
		return cWorkingDir() + u"tdata/novagram_"_q + id + u".tdesktop-theme"_q;
	};
	const auto makeChoice = [](const QString &id,
			const QString &title,
			const QString &desc,
			const char *bg,
			const char *panel,
			const char *inBubble,
			const char *outBubble,
			const char *accent,
			const char *fg,
			const char *sub) {
		return ThemeChoice{
			.id = id,
			.title = title,
			.desc = desc,
			.bg = QColor(QString::fromLatin1(bg)),
			.panel = QColor(QString::fromLatin1(panel)),
			.inBubble = QColor(QString::fromLatin1(inBubble)),
			.outBubble = QColor(QString::fromLatin1(outBubble)),
			.accent = QColor(QString::fromLatin1(accent)),
			.fg = QColor(QString::fromLatin1(fg)),
			.sub = QColor(QString::fromLatin1(sub)),
		};
	};
	auto choices = std::vector<ThemeChoice>();
	choices.push_back(makeChoice(
		u"night"_q,
		tr::lng_settings_novagram_theme(tr::now),
		isRu ? u"Тёмная тема по умолчанию"_q : u"Default dark theme"_q,
		"#0b0e14", "#151a23", "#1a2030", "#2a1f4d", "#7c5cff", "#e6eaf2", "#8b94a7"));
	choices.push_back(makeChoice(
		u"blackgreen"_q,
		isRu ? u"Чёрно-зелёная"_q : u"Black & Green"_q,
		isRu ? u"Чёрная тема с зелёным акцентом"_q : u"Black theme with green accents"_q,
		"#111311", "#1f231f", "#161916", "#323933", "#00ff11", "#f5f5f5", "#8a998c"));
	choices.push_back(makeChoice(
		u"amoled"_q,
		u"AMOLED"_q,
		isRu ? u"Чисто чёрная для OLED"_q : u"True black for OLED"_q,
		"#000000", "#09090a", "#141416", "#222226", "#f4f4f5", "#f5f5f5", "#8e8e93"));
	choices.push_back(makeChoice(
		u"black"_q,
		isRu ? u"Чёрная"_q : u"Black"_q,
		isRu ? u"Тёмная тема без синего оттенка"_q : u"Dark theme without a blue tint"_q,
		"#09090a", "#17171a", "#1e1e22", "#2a2a30", "#e4e4e7", "#f4f4f5", "#94949c"));
	choices.push_back(makeChoice(
		u"novaneon"_q,
		u"NovaNeon"_q,
		isRu ? u"Тёмная тема с неоном"_q : u"Dark theme with neon accents"_q,
		"#090b12", "#141728", "#1a1e33", "#1a3b5c", "#00e5ff", "#e8f1ff", "#8ea4c8"));
	choices.push_back(makeChoice(
		u"catppuccin"_q,
		u"Catppuccin Mocha"_q,
		isRu ? u"Пастельная тёмная палитра"_q : u"Pastel dark palette"_q,
		"#11111b", "#181825", "#313244", "#3e3557", "#cba6f7", "#cdd6f4", "#a6adc8"));
	choices.push_back(makeChoice(
		u"dracula"_q,
		u"Dracula"_q,
		isRu ? u"Тёмная тема с фиолетовым акцентом"_q : u"Dark theme with violet accents"_q,
		"#191a21", "#21222c", "#343746", "#443c68", "#bd93f9", "#f8f8f2", "#6272a4"));
	choices.push_back(makeChoice(
		u"novagold"_q,
		u"NovaGold"_q,
		isRu ? u"Золотые акценты, тёплый тёмный фон"_q : u"Gold accents, warm dark background"_q,
		"#0d0c08", "#1c190f", "#26200e", "#594507", "#f9c80e", "#fff8dc", "#cbb878"));
	choices.push_back(makeChoice(
		u"novagold_amoled"_q,
		u"NovaGold AMOLED"_q,
		isRu ? u"Золотые акценты на чистом чёрном"_q : u"Gold accents on true black"_q,
		"#000000", "#0d0b05", "#1c1708", "#544006", "#f9c80e", "#fff8dc", "#cbb878"));
	choices.push_back(makeChoice(
		u"novaamber_soft"_q,
		u"NovaAmber Soft"_q,
		isRu ? u"Янтарный акцент на тёмном фоне"_q : u"Amber accent on dark background"_q,
		"#0e0e10", "#1c1c1e", "#211f19", "#3a3015", "#d4a72c", "#f0eee8", "#a39a80"));
	choices.push_back(makeChoice(
		u"novaamber_amoled"_q,
		u"NovaAmber AMOLED"_q,
		isRu ? u"Янтарь на чистом чёрном"_q : u"Amber on true black"_q,
		"#000000", "#080809", "#151410", "#332910", "#d4a72c", "#f0eee8", "#a39a80"));

	const auto currentId = [=]() -> QString {
		const auto path = Window::Theme::Background()->themeObject().pathAbsolute;
		if (Novagram::NightThemeApplied()) {
			return u"night"_q;
		} else if (Novagram::BlackGreenThemeApplied()) {
			return u"blackgreen"_q;
		}
		for (const auto &choice : choices) {
			if (choice.id == u"night"_q || choice.id == u"blackgreen"_q) {
				continue;
			}
			if (path == forkPath(choice.id)) {
				return choice.id;
			}
		}
		return QString();
	};

	const auto galleryHolder = std::make_shared<QPointer<ThemeGallery>>();
	const auto onClick = [=](const QString &id) {
		if (Novagram::End4SyncEnabled()) {
			Novagram::SetEnd4SyncEnabled(false);
			if (end4TogglePtr) {
				end4TogglePtr->setChecked(false, Ui::Checkbox::NotifyAboutChange::DontNotify);
			}
		}
		if (Novagram::NoctaliaSyncEnabled()) {
			Novagram::SetNoctaliaSyncEnabled(false);
			if (noctaliaTogglePtr) {
				noctaliaTogglePtr->setChecked(false, Ui::Checkbox::NotifyAboutChange::DontNotify);
			}
		}
		const auto applyPath = [=](const QString &path, bool night) {
			if (Window::Theme::IsNightMode() == night) {
				Window::Theme::ApplyDefaultWithPath(path);
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ToggleNightModeWithConfirmation(window, [=] {
					Window::Theme::ToggleNightMode(path);
					Window::Theme::KeepApplied();
				});
			}
		};
		if (id == u"night"_q) {
			applyPath(nightPath, true);
		} else if (id == u"blackgreen"_q) {
			applyPath(blackGreenPath, true);
		} else {
			Novagram::ApplyForkTheme(id);
		}
		Novagram::Tags::TouchSettingsTimestamp();
		if (galleryHolder->get()) {
			galleryHolder->get()->refresh();
		}
	};
	const auto gallery = container->add(
		object_ptr<ThemeGallery>(
			container,
			choices,
			onClick,
			currentId),
		style::margins(8, 4, 8, 4));
	for (const auto &choice : choices) {
		RecordSettingRow(
			gallery,
			choice.title,
			choice.desc,
			u"theme тема оформление стиль "_q + choice.id);
	}
	*galleryHolder = gallery;
	gallery->refresh();
	Window::Theme::Background()->updates(
	) | rpl::on_next([=] {
		gallery->refresh();
	}, gallery->lifetime());
}

namespace {

constexpr auto kNovaGramIconSvg = R"SVG(
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">
  <defs>
    <!-- Паттерн для диагональной штриховки -->
    <pattern id="hatch" width="16" height="16" patternTransform="rotate(28)" patternUnits="userSpaceOnUse">
      <rect width="7" height="16" fill="#000000" />
    </pattern>
    <!-- Паттерн для сетки -->
    <pattern id="grid" width="26" height="26" patternTransform="rotate(-35)" patternUnits="userSpaceOnUse">
      <path d="M 26 0 L 0 0 0 26" fill="none" stroke="#000000" stroke-width="4.5" />
    </pattern>
    <!-- Клипы для левой и правой половины (со смещением по вертикали) -->
    <clipPath id="left-clip">
      <rect x="0" y="0" width="496" height="1024" />
    </clipPath>
    <clipPath id="right-clip">
      <rect x="528" y="0" width="496" height="1024" />
    </clipPath>
  </defs>

  <!-- Желтый фон -->
  <rect width="1024" height="1024" fill="#F9C80E" />

  <!-- Центральная ось разреза -->
  <g stroke="#000000" stroke-width="5">
    <line x1="496" y1="150" x2="496" y2="870" stroke-dasharray="16 12" />
    <line x1="512" y1="120" x2="512" y2="900" />
    <line x1="528" y1="140" x2="528" y2="880" stroke-dasharray="40 12 6 12" />
  </g>

  <!-- ЛЕВАЯ ПОЛОВИНА (смещена вниз на 55px) -->
  <g clip-path="url(#left-clip)" transform="translate(0, 55)">
    <!-- Конструктивистские лучи на фоне -->
    <line x1="160" y1="220" x2="496" y2="556" stroke="#000000" stroke-width="5" />
    <line x1="120" y1="260" x2="496" y2="636" stroke="#000000" stroke-width="5" />
    <polygon points="220,390 250,360 360,470 330,500" fill="#000000" />
    <polygon points="105,710 496,319 514,337 123,728" fill="#000000" />
    <line x1="170" y1="740" x2="360" y2="550" stroke="#000000" stroke-width="4" />
    <line x1="190" y1="760" x2="380" y2="570" stroke="#000000" stroke-width="4" />
    <polygon points="260,820 496,584 516,604 280,840" fill="#000000" />

    <!-- Основной контур самолетика -->
    <!-- Верхнее крыло -->
    <polygon points="85,550 855,205 265,650" fill="#F9C80E" stroke="#000000" stroke-width="8" stroke-linejoin="miter" />
    <!-- Сетка внутри верхнего крыла -->
    <polygon points="360,425 496,365 496,475 415,535" fill="url(#grid)" stroke="#000000" stroke-width="5" />
    <!-- Глитч-зубцы на верхнем крыле -->
    <polygon points="85,550 280,462 310,490 250,515 340,485 370,510 290,545 390,515 415,540 265,650" fill="#000000" />
    <polygon points="210,420 270,410 245,440" fill="#000000" />
    <polygon points="280,385 330,375 310,400" fill="#000000" />

    <!-- Центральный сгиб (штриховка) -->
    <polygon points="265,650 855,205 345,715" fill="url(#hatch)" stroke="#000000" stroke-width="7" />
    <polygon points="265,650 496,475 496,535 310,680" fill="#000000" />

    <!-- Нижний киль -->
    <polygon points="345,715 496,600 496,760 345,845" fill="#F9C80E" stroke="#000000" stroke-width="7" />
    <line x1="345" y1="715" x2="496" y2="670" stroke="#000000" stroke-width="6" />
    <polygon points="345,745 415,725 345,845" fill="url(#hatch)" />
  </g>

  <!-- ПРАВАЯ ПОЛОВИНА (смещена вверх на 55px) -->
  <g clip-path="url(#right-clip)" transform="translate(0, -55)">
    <!-- Конструктивистские лучи на фоне -->
    <polygon points="528,260 660,128 680,148 528,300" fill="#000000" />
    <polygon points="528,690 820,398 842,420 528,734" fill="#000000" />
    <polyline points="528,640 730,842 840,842 910,912" fill="none" stroke="#000000" stroke-width="5" />
    <line x1="528" y1="670" x2="710" y2="852" stroke="#000000" stroke-width="4" />

    <!-- Основной контур самолетика -->
    <!-- Верхнее крыло (нос) -->
    <polygon points="85,550 855,205 265,650" fill="#F9C80E" stroke="#000000" stroke-width="8" stroke-linejoin="miter" />
    <line x1="575" y1="330" x2="575" y2="415" stroke="#000000" stroke-width="4" stroke-dasharray="12 8" />

    <!-- Центральный сгиб (штриховка) -->
    <polygon points="265,650 855,205 345,715" fill="url(#hatch)" stroke="#000000" stroke-width="7" />
    <polygon points="528,452 670,345 528,530" fill="#000000" />

    <!-- Нижнее крыло и глитч-осколки -->
    <polygon points="345,715 855,205 565,795" fill="#F9C80E" stroke="#000000" stroke-width="8" stroke-linejoin="miter" />
    <!-- Сетка в нижней части -->
    <polygon points="528,620 620,545 675,660 565,795 528,750" fill="url(#grid)" stroke="#000000" stroke-width="5" />
    <!-- Глитч-разрывы справа -->
    <polygon points="528,530 740,320 710,390 770,360 720,450 660,470 690,520 590,580" fill="#000000" />
    <polygon points="750,480 810,430 795,495 745,515" fill="#000000" />
    <polygon points="690,560 760,515 735,585 675,605" fill="#000000" />
    <polygon points="645,635 715,595 695,665 640,675" fill="#000000" />
  </g>
</svg>
)SVG";

struct IconVariant {
	const char *id;
	const char *label;
	const char *bg;
	const char *ink;
};

constexpr IconVariant kNovaGramIconVariants[] = {
	{ "gold", "NovaGold", "#F9C80E", "#000000" },
	{ "amber", "NovaAmber", "#D4A72C", "#0E0E10" },
	{ "amoled", "AMOLED Gold", "#000000", "#F9C80E" },
	{ "dark_white", "Black & White", "#09090A", "#F4F4F5" },
	{ "white_dark", "White & Black", "#F4F4F5", "#09090A" },
	{ "neon", "NovaNeon", "#090B12", "#00E5FF" },
	{ "dracula", "Dracula", "#282A36", "#BD93F9" },
	{ "catppuccin", "Catppuccin", "#1E1E2E", "#CBA6F7" },
	{ "matrix", "Matrix", "#0B120C", "#00FF41" },
};

[[nodiscard]] QString IconChoiceFilePath() {
	return cWorkingDir() + u"tdata/novagram_icon.txt"_q;
}

[[nodiscard]] QString LoadSavedIconChoice() {
	QFile f(IconChoiceFilePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return u"gold"_q;
	}
	const auto id = QString::fromUtf8(f.readAll()).trimmed();
	for (const auto &v : kNovaGramIconVariants) {
		if (id == QString::fromLatin1(v.id)) {
			return id;
		}
	}
	return u"gold"_q;
}

void SaveIconChoice(const QString &id) {
	QFile f(IconChoiceFilePath());
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(id.toUtf8());
	}
}

[[nodiscard]] QImage RenderNovaGramIcon(const IconVariant &v, int px) {
	QByteArray svg(kNovaGramIconSvg);
	svg.replace("#F9C80E", "__NG_BG__");
	svg.replace("#000000", "__NG_INK__");
	svg.replace("__NG_BG__", v.bg);
	svg.replace("__NG_INK__", v.ink);
	QSvgRenderer renderer(svg);
	QImage img(px, px, QImage::Format_ARGB32_Premultiplied);
	img.fill(Qt::transparent);
	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing, true);
	QPainterPath clip;
	clip.addRoundedRect(QRectF(0, 0, px, px), px * 0.22, px * 0.22);
	p.setClipPath(clip);
	renderer.render(&p, QRectF(0, 0, px, px));
	return img;
}

void ApplyNovaGramIcon(const IconVariant &v) {
	QIcon icon;
	for (const auto sz : { 32, 64, 128, 256 }) {
		icon.addPixmap(QPixmap::fromImage(RenderNovaGramIcon(v, sz)));
	}
	QGuiApplication::setWindowIcon(icon);
	SaveIconChoice(QString::fromLatin1(v.id));
}

class IconPickerTile final : public Ui::RippleButton {
public:
	IconPickerTile(QWidget *parent, IconVariant variant, Fn<void()> onClick)
	: Ui::RippleButton(parent, st::settingsButtonNoIcon.ripple)
	, _variant(variant)
	, _preview(RenderNovaGramIcon(variant, 96)) {
		setPointerCursor(true);
		setClickedCallback(std::move(onClick));
	}
	void setSelected(bool selected) {
		if (_selected != selected) {
			_selected = selected;
			update();
		}
	}
	[[nodiscard]] QString id() const {
		return QString::fromLatin1(_variant.id);
	}
	QString accessibilityName() override {
		return QString::fromUtf8(_variant.label);
	}

protected:
	int resizeGetHeight(int) override {
		return 88;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect().adjusted(0, 0, -1, -1);
		const auto over = isOver() || isDown();
		PaintSettingsCard(p, r, over, 11.0);
		if (_selected) {
			p.setPen(QPen(st::windowBgActive->c, 1.8));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), 10, 10);
		}
		const auto iconSize = 46;
		const QRect iconRect((width() - iconSize) / 2, 10, iconSize, iconSize);
		p.drawImage(iconRect, _preview);
		p.setPen(st::windowFg);
		p.setFont(_selected ? st::semiboldFont : st::normalFont);
		p.drawText(
			QRect(4, 60, width() - 8, 20),
			Qt::AlignCenter,
			(_selected ? st::semiboldFont : st::normalFont)->elided(
				QString::fromUtf8(_variant.label),
				std::max(1, width() - 8)));
		if (_selected) {
			const QRect badge(width() - 22, 6, 16, 16);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgActive);
			p.drawEllipse(badge);
			QPen check(st::activeButtonFg->c, 1.6);
			check.setCapStyle(Qt::RoundCap);
			check.setJoinStyle(Qt::RoundJoin);
			p.setPen(check);
			const auto cx = badge.center().x();
			const auto cy = badge.center().y();
			p.drawLine(QPointF(cx - 3, cy), QPointF(cx - 0.5, cy + 2.5));
			p.drawLine(QPointF(cx - 0.5, cy + 2.5), QPointF(cx + 3.5, cy - 2.5));
		}
		Q_UNUSED(e);
	}

private:
	IconVariant _variant;
	QImage _preview;
	bool _selected = false;
};

class IconPickerGrid final : public Ui::RpWidget {
public:
	IconPickerGrid(QWidget *parent, QString currentId, Fn<void(const IconVariant&)> onPick)
	: Ui::RpWidget(parent) {
		for (const auto &v : kNovaGramIconVariants) {
			auto *tile = Ui::CreateChild<IconPickerTile>(this, v, [=] {
				for (auto *t : _tiles) {
					t->setSelected(t->id() == QString::fromLatin1(v.id));
				}
				onPick(v);
			});
			tile->setSelected(currentId == QString::fromLatin1(v.id));
			tile->show();
			_tiles.push_back(tile);
		}
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto cols = (newWidth >= 420) ? 3 : 2;
		const auto gap = 8;
		const auto tileH = 88;
		const auto tileW = std::max(1, (newWidth - gap * (cols - 1)) / cols);
		for (auto i = 0; i != int(_tiles.size()); ++i) {
			const auto row = i / cols;
			const auto col = i % cols;
			_tiles[i]->setGeometry(col * (tileW + gap), row * (tileH + gap), tileW, tileH);
		}
		const auto count = int(_tiles.size());
		const auto rows = (count + cols - 1) / cols;
		return rows * tileH + std::max(0, rows - 1) * gap;
	}

private:
	std::vector<IconPickerTile*> _tiles;
};

} // namespace

void FillAppearanceAndScroll(
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Внешний вид и Premium"_q : u"Appearance & Premium"_q));

	AddToggle(container, isRu, OptionHidePremiumStar,
		u"Скрывать Premium-иконки"_q,
		u"Hide Premium icons"_q,
		u"Убирает звёздочки Premium и эмодзи-статусы рядом с именами."_q,
		u"Hides Premium stars and emoji statuses next to names."_q);
	AddToggle(container, isRu, OptionHidePremium,
		u"Скрывать рекламу Premium"_q,
		u"Hide Premium promos"_q,
		u"Скрывает упоминания Telegram Premium в настройках."_q,
		u"Hides Telegram Premium promos in settings."_q);
	AddToggle(container, isRu, OptionDeletedGhostIcon,
		u"Призрак у удалённых аккаунтов"_q,
		u"Ghost on deleted accounts"_q,
		u"Показывает иконку призрака вместо стандартной заглушки."_q,
		u"Shows a ghost icon for deleted accounts."_q);
	AddToggle(container, isRu, OptionRecentOnlineDots,
		u"Жёлтая точка недавнего онлайна"_q,
		u"Yellow dot for recent online"_q,
		u"Отмечает жёлтой точкой пользователей, бывших в сети за последние 3 часа."_q,
		u"Marks users seen within the last 3 hours with a yellow dot."_q);
	AddToggle(container, isRu, OptionTrackLastSeenLocally,
		u"Локально запоминать время захода"_q,
		u"Track last seen locally"_q,
		u"Сохраняет последнее известное время онлайна при скрытом статусе."_q,
		u"Preserves last observed online time when status becomes hidden."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Иконка приложения"_q : u"App icon"_q));
	const auto iconGrid = container->add(
		object_ptr<IconPickerGrid>(
			container,
			LoadSavedIconChoice(),
			[=](const IconVariant &v) {
				ApplyNovaGramIcon(v);
			}),
		style::margins(kContentMarginX, 4, kContentMarginX, 8));
	RecordSettingRow(
		iconGrid,
		isRu ? u"Иконка приложения"_q : u"App icon"_q,
		isRu ? u"Варианты иконки приложения."_q : u"App icon variants."_q,
		u"icon иконка logo логотип svg gold amber amoled neon dracula catppuccin matrix"_q);
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Эффекты и анимации"_q : u"Effects & animations"_q));
	AddToggle(container, isRu, OptionClassicUi,
		u"Классический интерфейс"_q,
		u"Classic UI"_q,
		u"Без размытия обоев и анимаций."_q,
		u"No wallpaper blur or animations."_q);
	AddToggle(container, isRu, OptionDisableAnimations,
		u"Отключить анимации"_q,
		u"Disable animations"_q,
		u"Переходы, ripple и hover срабатывают сразу."_q,
		u"Transitions, ripples and hover states apply immediately."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Прокрутка"_q : u"Scrolling"_q));

	AddBaseToggle(container, isRu, Ui::kOptionSmoothScroll,
		u"Плавный скролл колёсиком"_q,
		u"Smooth mouse wheel scroll"_q,
		u"Добавляет инерцию и сглаживание при прокрутке мышью."_q,
		u"Adds smooth inertia to mouse wheel scrolling."_q);
	AddBaseToggle(container, isRu, Ui::kOptionSmoothScrollJuicy,
		u"Повышенная плавность"_q,
		u"Extra smooth scrolling"_q,
		u"Более мягкая кривая анимации скролла."_q,
		u"Softer animation curve for smooth scrolling."_q);

	auto &stepOpt = base::options::lookup<int>(Ui::kOptionSmoothScrollStepPercent);
	const auto initialPercent = std::clamp(
		stepOpt.value() > 0
			? stepOpt.value()
			: (base::options::lookup<bool>(Ui::kOptionSmoothScrollFast).value() ? 30 : 0),
		0,
		500);
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			isRu ? u"Увеличение шага скролла"_q : u"Scroll step boost"_q,
			st::defaultFlatLabel),
		st::settingsCheckboxPadding);
	auto sliderWithLabel = Settings::MakeSliderWithLabel(
		container,
		st::settingsScale,
		st::settingsScaleLabel,
		st::normalFont->spacew * 2,
		st::settingsScaleLabel.style.font->width("+500%"),
		true);
	const auto stepSliderWidget = sliderWithLabel.widget.data();
	container->add(std::move(sliderWithLabel.widget), st::settingsBigScalePadding);
	RecordSettingRow(
		stepSliderWidget,
		isRu ? u"Увеличение шага скролла"_q : u"Scroll step boost"_q,
		isRu ? u"Скорость прокрутки колёсиком мыши."_q : u"Mouse wheel scrolling step multiplier."_q,
		u"scroll скорость прокрутка колесо wheel speed"_q);
	const auto slider = sliderWithLabel.slider;
	const auto label = sliderWithLabel.label;
	const auto updateLabel = [=](int percent) {
		label->setText(u"+%1%"_q.arg(percent));
	};
	updateLabel(initialPercent);
	slider->setPseudoDiscrete(
		51,
		[](int index) { return index * 10; },
		initialPercent,
		[=](int percent) {
			updateLabel(percent);
			base::options::lookup<int>(Ui::kOptionSmoothScrollStepPercent).set(percent);
			base::options::lookup<bool>(Ui::kOptionSmoothScrollFast).set(false);
			Core::App().saveSettingsDelayed();
		});
}

void FillOutsideTelegram(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Сохранение сообщений"_q : u"Keep messages"_q));
	AddDescription(container, isRu
		? u"Эти функции могут противоречить API Terms и политике Telegram. Возможны ограничения API, предупреждение в профиле или ограничение аккаунта."_q
		: u"These features may violate Telegram API Terms and policy. API restrictions, a profile warning or account limits are possible."_q);

	AddToggle(container, isRu, OptionSaveDeletedMessages,
		u"Сохранять удалённые сообщения"_q,
		u"Save deleted messages"_q,
		u"Оставляет удалённые собеседником сообщения локально."_q,
		u"Keeps messages deleted by others locally."_q);
	AddToggle(container, isRu, OptionSaveEditedMessages,
		u"Сохранять историю правок"_q,
		u"Save edit history"_q,
		u"Запоминает старые версии изменённых сообщений."_q,
		u"Stores previous versions of edited messages."_q);

	const auto keepConfigTitle = isRu
		? u"Настройки по типам чатов"_q
		: u"Settings per chat type"_q;
	const auto keepConfigDesc = isRu
		? u"Отдельные правила сохранения для личных чатов, групп и каналов."_q
		: u"Per-chat-type rules for keeping deleted and edited messages."_q;
	AddActionRow(
		container,
		keepConfigTitle,
		keepConfigDesc,
		[=] {
			Novagram::Keep::ShowConfigBox(controller);
		});

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Режим призрака"_q : u"Ghost mode"_q));
	AddToggle(container, isRu, OptionGhostReadMessages,
		u"Не читать сообщения"_q,
		u"Don't read messages"_q,
		u"Не отправляет подтверждение прочтения при открытии чата."_q,
		u"Does not send read receipts when opening chats."_q);
	AddToggle(container, isRu, OptionGhostReadStories,
		u"Не читать истории"_q,
		u"Don't read stories"_q,
		u"Просмотр историй без отметки в списке зрителей."_q,
		u"View stories without appearing in the viewers list."_q);
	AddToggle(container, isRu, OptionGhostTyping,
		u"Скрывать «печатает»"_q,
		u"Hide typing status"_q,
		u"Не отправляет статус набора текста и записи голосовых."_q,
		u"Suppresses typing and voice recording indicators."_q);
	AddToggle(container, isRu, OptionGhostOnline,
		u"Скрывать «в сети»"_q,
		u"Hide online status"_q,
		u"Не обновляет ваш онлайн-статус при работе в клиенте."_q,
		u"Prevents sending online presence updates."_q);
	AddToggle(container, isRu, OptionGhostReadOnReply,
		u"Читать при ответе"_q,
		u"Mark read on reply"_q,
		u"Отмечает чат прочитанным только после отправки ответа."_q,
		u"Marks chat as read only when you send a reply."_q);
	AddToggle(container, isRu, OptionGhostUsers,
		u"Призрак в личных чатах"_q,
		u"Ghost in private chats"_q);
	AddToggle(container, isRu, OptionGhostGroups,
		u"Призрак в группах"_q,
		u"Ghost in groups"_q);
	AddToggle(container, isRu, OptionGhostChannels,
		u"Призрак в каналах"_q,
		u"Ghost in channels"_q);
	{
		const auto selfId = controller->session().userId().bare;
		const auto modeLabel = [=](Keep::Mode m) {
			const auto prefix = isRu ? u"Призрак для аккаунта: "_q : u"Ghost for account: "_q;
			if (m == Keep::Mode::Always) return prefix + (isRu ? u"всегда"_q : u"always"_q);
			if (m == Keep::Mode::Never) return prefix + (isRu ? u"выкл"_q : u"off"_q);
			return prefix + (isRu ? u"по умолчанию"_q : u"default"_q);
		};
		auto gStream = std::make_shared<rpl::event_stream<QString>>();
		const auto gBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(modeLabel(Novagram::Ghost::GetAccountMode(selfId)))
					| rpl::then(gStream->events()),
				st::settingsButtonNoIcon));
		RecordSettingRow(
			gBtn,
			isRu ? u"Призрак для аккаунта"_q : u"Ghost for account"_q,
			isRu ? u"Отдельное правило режима призрака для текущего аккаунта."_q : u"Per-account Ghost Mode override."_q,
			u"ghost account аккаунт призрак"_q);
		gBtn->setClickedCallback([=] {
			const auto cur = Novagram::Ghost::GetAccountMode(selfId);
			const auto next = (cur == Keep::Mode::Inherit)
				? Keep::Mode::Always
				: (cur == Keep::Mode::Always)
				? Keep::Mode::Never
				: Keep::Mode::Inherit;
			Novagram::Ghost::SetAccountMode(selfId, next);
			gStream->fire(modeLabel(next));
		});
	}

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Обход ограничений"_q : u"Bypassing restrictions"_q));

	AddToggle(container, isRu, OptionAllowCopyProtected,
		u"Копирование в защищённых чатах"_q,
		u"Allow copy in protected chats"_q,
		u"Разрешает копировать текст при запрете пересылки."_q,
		u"Allows copying text in copy-protected chats."_q);

	const auto adblockTitle = isRu
		? u"Блокировать рекламу и промо"_q
		: u"Block ads & sponsored"_q;
	const auto adblockDesc = isRu
		? u"Скрывает рекламные посты и промо-блоки Telegram."_q
		: u"Hides sponsored messages and promo blocks."_q;
	const auto adblock = container->add(
		object_ptr<SettingsToggleRow>(
			container,
			adblockTitle,
			adblockDesc,
			Novagram::AdBlock::IsEnabled()),
		style::margins(kContentMarginX, 3, kContentMarginX, 3));
	RecordSettingRow(
		adblock,
		adblockTitle,
		adblockDesc,
		u"adblock реклама промо блокировка ads sponsored"_q);
	adblock->checkedChanges(
	) | rpl::on_next([](bool checked) {
		Novagram::AdBlock::SetEnabled(checked);
	}, adblock->lifetime());

	AddToggle(container, isRu, OptionLocalPremium,
		u"Локальный Telegram Premium"_q,
		u"Local Telegram Premium"_q,
		u"Серверные лимиты и реклама не отключаются."_q,
		u"Server limits and sponsored messages stay active."_q);
}

void FillNetwork(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	const auto tgCb = AddToggle(container, isRu, OptionTgWsProxyEnabled,
		u"Встроенный tg-ws-proxy"_q,
		u"Built-in tg-ws-proxy"_q,
		u"Локальный мост MTProto → WebSocket."_q,
		u"Local MTProto → WebSocket bridge."_q);
	tgCb->checkedChanges() | rpl::on_next([](bool checked) {
		TgWs::ApplyProxyToTelegram(checked);
	}, tgCb->lifetime());

	const auto portText = std::make_shared<rpl::variable<QString>>(isRu
		? u"Порт tg-ws-proxy: %1"_q.arg(OptionTgWsProxyPort.value())
		: u"tg-ws-proxy port: %1"_q.arg(OptionTgWsProxyPort.value()));
	const auto portBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			portText->value(),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		portBtn,
		isRu ? u"Порт tg-ws-proxy"_q : u"tg-ws-proxy port"_q,
		isRu ? u"Локальный SOCKS5-порт встроенного WebSocket-прокси."_q : u"Local SOCKS5 port of the built-in WebSocket proxy."_q,
		u"tg-ws-proxy port порт прокси proxy socks"_q);
	portBtn->setClickedCallback([=] {
		ShowTextPromptBox(
			controller,
			isRu ? u"Порт tg-ws-proxy"_q : u"tg-ws-proxy port"_q,
			isRu ? u"Укажите локальный порт (по умолчанию 1080)"_q : u"Local SOCKS5 port (default 1080)"_q,
			QString::number(OptionTgWsProxyPort.value()),
			[=](QString val) {
				bool ok = false;
				const int port = val.toInt(&ok);
				if (ok && port > 0 && port <= 65535) {
					OptionTgWsProxyPort.set(port);
					Novagram::Tags::TouchSettingsTimestamp();
					Core::App().saveSettingsDelayed();
					*portText = isRu
						? u"Порт tg-ws-proxy: %1"_q.arg(port)
						: u"tg-ws-proxy port: %1"_q.arg(port);
					if (OptionTgWsProxyEnabled.value()) {
						TgWs::Restart();
						TgWs::ApplyProxyToTelegram(true);
					}
				}
			});
	});

	const auto dcMapBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"DC IP-маппинг / домен"_q : u"DC IP mapping / domain"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		dcMapBtn,
		isRu ? u"DC IP-маппинг / домен"_q : u"DC IP mapping / domain"_q,
		isRu ? u"Соответствие дата-центров IP-адресам или домену."_q : u"Datacenter to IP address or domain mapping."_q,
		u"dc ip map маппинг домен прокси datacenter"_q);
	dcMapBtn->setClickedCallback([=] {
		ShowTextPromptBox(
			controller,
			isRu ? u"DC IP-маппинг / домен"_q : u"DC IP mapping / domain"_q,
			u"2:149.154.167.220, 4:149.154.167.220 | domain:host"_q,
			OptionTgWsDcMap.value(),
			[](QString val) {
				OptionTgWsDcMap.set(val);
				Novagram::Tags::TouchSettingsTimestamp();
				Core::App().saveSettingsDelayed();
			});
	});

	const auto logBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Лог tg-ws-proxy"_q : u"tg-ws-proxy log"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		logBtn,
		isRu ? u"Лог tg-ws-proxy"_q : u"tg-ws-proxy log"_q,
		isRu ? u"Просмотр и очистка журнала локального прокси."_q : u"View and clear the local proxy log."_q,
		u"tg-ws-proxy log лог журнал прокси"_q);
	logBtn->setClickedCallback([=] {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setWidth(kSettingsBoxWidth);
			box->setTitle(rpl::single(isRu ? u"Лог tg-ws-proxy"_q : u"tg-ws-proxy log"_q));
			const auto text = TgWs::LogsText();
			box->addRow(object_ptr<Ui::FlatLabel>(box, text, st::boxLabel));
			box->addButton(rpl::single(isRu ? u"Копировать"_q : u"Copy"_q), [=] {
				QGuiApplication::clipboard()->setText(text);
				Ui::Toast::Show(isRu ? u"Лог скопирован"_q : u"Log copied"_q);
			});
			box->addButton(rpl::single(isRu ? u"Очистить"_q : u"Clear"_q), [=] {
				TgWs::ClearLogs();
				box->closeBox();
			});
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
	});

	const auto emBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Экстренный прокси"_q : u"Emergency proxy"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		emBtn,
		isRu ? u"Экстренный прокси"_q : u"Emergency proxy"_q,
		isRu ? u"Быстрый ввод и подключение запасного прокси."_q : u"Quickly add and connect a fallback proxy."_q,
		u"emergency proxy экстренный прокси socks mtproto"_q);
	emBtn->setClickedCallback([=] {
		ShowTextPromptBox(
			controller,
			isRu ? u"Экстренный прокси"_q : u"Emergency proxy"_q,
			u"host:port[:secret | user:pass]"_q,
			OptionEmergencyProxy.value(),
			[=](QString val) {
				OptionEmergencyProxy.set(val);
				Novagram::Tags::TouchSettingsTimestamp();
				Core::App().saveSettingsDelayed();
				QString host;
				QStringList restParts;
				if (val.startsWith('[')) {
					const auto closeIdx = val.indexOf(']');
					if (closeIdx > 1) {
						host = val.mid(1, closeIdx - 1).trimmed();
						if (closeIdx + 1 < val.size() && val[closeIdx + 1] == ':') {
							restParts = val.mid(closeIdx + 2).split(':');
						}
					}
				} else {
					const auto parts = val.split(':');
					if (!parts.isEmpty()) {
						host = parts[0].trimmed();
						restParts = parts.mid(1);
					}
				}
				if (!host.isEmpty() && !restParts.isEmpty()) {
					bool ok = false;
					const int port = restParts[0].trimmed().toInt(&ok);
					if (ok && port > 0 && port <= 65535) {
						MTP::ProxyData p;
						p.host = host;
						p.port = uint16(port);
						if (restParts.size() == 2) {
							p.type = MTP::ProxyData::Type::Mtproto;
							p.password = restParts[1].trimmed();
						} else {
							p.type = MTP::ProxyData::Type::Socks5;
							if (restParts.size() >= 3) {
								p.user = restParts[1].trimmed();
								p.password = restParts[2].trimmed();
							}
						}
						auto &proxies = Core::App().settings().proxy();
						auto list = proxies.list();
						list.push_back(p);
						proxies.setList(std::move(list));
						Core::App().setCurrentProxy(p, MTP::ProxyData::Settings::Enabled);
						Ui::Toast::Show(isRu ? u"Экстренный прокси включён"_q : u"Emergency proxy enabled"_q);
					}
				}
			});
	});

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(u"Cloudflare Proxy"_q));

	AddToggle(container, isRu, OptionCfProxyEnabled,
		u"Включить CF-прокси"_q,
		u"Enable CF-Proxy"_q,
		u"Направляет WebSocket-трафик Telegram через Cloudflare CDN."_q,
		u"Routes Telegram WebSocket traffic through Cloudflare CDN."_q);
	AddToggle(container, isRu, OptionCfProxyHttp2,
		u"Мультиплексирование медиа (HTTP/2)"_q,
		u"HTTP/2 media multiplexing"_q);
	AddToggle(container, isRu, OptionCfProxyCustomDomain,
		u"Свой домен CF-прокси"_q,
		u"Custom CF-Proxy domain"_q);

	const auto cfDomainBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Домен CF-прокси"_q : u"CF-Proxy domain"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		cfDomainBtn,
		isRu ? u"Домен CF-прокси"_q : u"CF-Proxy domain"_q,
		isRu ? u"Пользовательский домен для Cloudflare-прокси."_q : u"Custom domain for Cloudflare proxy."_q,
		u"cloudflare cf proxy domain домен прокси"_q);
	cfDomainBtn->setClickedCallback([=] {
		ShowTextPromptBox(
			controller,
			isRu ? u"Свой домен CF-прокси"_q : u"Custom CF-Proxy domain"_q,
			u"proxy.example.com"_q,
			OptionCfProxyDomain.value(),
			[](QString val) {
				OptionCfProxyDomain.set(val);
				Core::App().saveSettingsDelayed();
			});
	});

	const auto cfTestBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Тест CF-прокси"_q : u"Test CF-Proxy"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		cfTestBtn,
		isRu ? u"Тест CF-прокси"_q : u"Test CF-Proxy"_q,
		isRu ? u"Проверить доступность домена Cloudflare-прокси."_q : u"Check availability of the Cloudflare proxy domain."_q,
		u"cloudflare cf proxy test тест проверка"_q);
	cfTestBtn->setClickedCallback([=] {
		const auto domain = OptionCfProxyCustomDomain.value() && !OptionCfProxyDomain.value().trimmed().isEmpty()
			? OptionCfProxyDomain.value().trimmed()
			: u"kws2.web.telegram.org"_q;
		TgWs::TestDomain(domain, [=](bool ok, int, QString msg) {
			const auto prefix = isRu
				? (ok ? u"CF-прокси: "_q : u"CF-прокси ошибка: "_q)
				: (ok ? u"CF-Proxy: "_q : u"CF-Proxy error: "_q);
			Ui::Toast::Show(prefix + msg);
		});
	});

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Загрузка и скорость"_q : u"Downloads & speed"_q));

	AddToggle(container, isRu, OptionBoostNetworkSpeed,
		u"Ускорение загрузки файлов"_q,
		u"Boost file download speed"_q,
		u"Увеличивает параллельное окно MTProto-загрузки для больших файлов."_q,
		u"Increases parallel MTProto download window for large files."_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(u"Cloudflare Worker"_q));

	AddToggle(container, isRu, OptionCfWorkerEnabled,
		u"Включить Cloudflare Worker"_q,
		u"Enable Cloudflare Worker"_q,
		u"Домены *.workers.dev для WebSocket-моста с переключением."_q,
		u"*.workers.dev domains for WebSocket bridge with failover."_q);

	const auto workerDomainsBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu
				? u"Домены Cloudflare Worker"_q
				: u"Cloudflare Worker domains"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		workerDomainsBtn,
		isRu ? u"Cloudflare Worker домены"_q : u"Cloudflare Worker domains"_q,
		isRu ? u"Список доменов *.workers.dev для WebSocket-моста."_q : u"List of *.workers.dev domains for the WebSocket bridge."_q,
		u"cloudflare worker домены прокси domains bridge"_q);
	workerDomainsBtn->setClickedCallback([=] {
		ShowTextPromptBox(
			controller,
			isRu ? u"Домены Cloudflare Worker"_q : u"Cloudflare Worker domains"_q,
			u"tg1.example.workers.dev, tg2.example.workers.dev"_q,
			OptionCfWorkerDomains.value(),
			[](QString val) {
				OptionCfWorkerDomains.set(val);
				Core::App().saveSettingsDelayed();
			});
	});

	const auto workerTestBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu ? u"Тест Cloudflare Worker"_q : u"Test Cloudflare Worker"_q),
			st::settingsButtonNoIcon));
	RecordSettingRow(
		workerTestBtn,
		isRu ? u"Тест Cloudflare Worker"_q : u"Test Cloudflare Worker"_q,
		isRu ? u"Проверить доступность домена Cloudflare Worker."_q : u"Check availability of the Cloudflare Worker domain."_q,
		u"cloudflare worker test тест проверка"_q);
	workerTestBtn->setClickedCallback([=] {
		const auto parts = OptionCfWorkerDomains.value().split(
			QRegularExpression(u"[,;\\s]+"_q),
			Qt::SkipEmptyParts);
		if (parts.isEmpty()) {
			Ui::Toast::Show(isRu ? u"Сначала укажите домены Worker"_q : u"Enter Worker domains first"_q);
			return;
		}
		TgWs::TestDomain(parts.first(), [=](bool ok, int, QString msg) {
			const auto prefix = isRu
				? (ok ? u"Worker: "_q : u"Worker ошибка: "_q)
				: (ok ? u"Worker: "_q : u"Worker error: "_q);
			Ui::Toast::Show(prefix + msg);
		});
	});
}

void FillSyncAndBackup(
		not_null<Window::SessionController*> controller,
		not_null<Ui::VerticalLayout*> container,
		bool isRu) {
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Обмен с телефоном"_q : u"Phone exchange"_q));
	AddActionRow(
		container,
		isRu ? u"Синхронизация с телефоном"_q : u"Sync with phone"_q,
		isRu
			? u"QR-код, статус подключения, ручное обновление, логи и история обмена."_q
			: u"QR code, connection status, manual refresh, logs and exchange history."_q,
		[=] { Novagram::Tags::ShowTagsBox(controller); });

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Резервная копия"_q : u"Backup"_q));
	AddActionRow(
		container,
		isRu ? u"Экспортировать настройки в буфер"_q : u"Export settings to clipboard"_q,
		isRu
			? u"Сохраняет JSON-конфиг NovaGram в буфер обмена."_q
			: u"Copies the NovaGram JSON config to the clipboard."_q,
		[=] {
			const auto obj = Novagram::Tags::ExportSettingsJson();
			QGuiApplication::clipboard()->setText(
				QString::fromUtf8(
					QJsonDocument(obj).toJson(QJsonDocument::Indented)));
			Ui::Toast::Show(isRu
				? u"Настройки скопированы в буфер"_q
				: u"Settings copied to clipboard"_q);
		});
	AddActionRow(
		container,
		isRu ? u"Импортировать настройки из буфера"_q : u"Import settings from clipboard"_q,
		isRu
			? u"Применяет JSON-настройки из буфера обмена."_q
			: u"Applies JSON settings from the clipboard."_q,
		[=] {
			const auto text = QGuiApplication::clipboard()->text().trimmed();
			const auto doc = QJsonDocument::fromJson(text.toUtf8());
			if (!doc.isObject()) {
				Ui::Toast::Show(isRu
					? u"В буфере нет корректного JSON"_q
					: u"Clipboard has no valid JSON"_q);
				return;
			}
			Novagram::Tags::ApplySettingsJson(doc.object());
			Ui::Toast::Show(isRu
				? u"Настройки импортированы"_q
				: u"Settings imported"_q);
		});

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Обновления"_q : u"Updates"_q));
	const auto updateWrap = container->add(
		object_ptr<Ui::VerticalLayout>(container));
	auto latestInfo = std::make_shared<Novagram::Updater::UpdateInfo>();
	auto updating = std::make_shared<bool>(false);
	const auto rebuildUpdateBtn = [=,
			weakWrap = QPointer<Ui::VerticalLayout>(updateWrap)] {
		if (!weakWrap) {
			return;
		}
		while (weakWrap->count() > 0) {
			delete weakWrap->widgetAt(0);
		}
		if (!latestInfo->available) {
			weakWrap->resizeToWidth(weakWrap->width());
			return;
		}
		const auto mode = Novagram::Updater::DetectInstallMode();
		const auto title = (mode == Novagram::Updater::InstallMode::Aur)
			? (isRu
				? u"Обновить до %1 (paru)"_q.arg(latestInfo->tag)
				: u"Update to %1 (paru)"_q.arg(latestInfo->tag))
			: (isRu
				? u"Обновить до %1"_q.arg(latestInfo->tag)
				: u"Update to %1"_q.arg(latestInfo->tag));
		const auto desc = (mode == Novagram::Updater::InstallMode::Aur)
			? (isRu
				? u"Откроет терминал с командой paru -Syu novagram-desktop-bin."_q
				: u"Opens a terminal running paru -Syu novagram-desktop-bin."_q)
			: (mode == Novagram::Updater::InstallMode::AppImage)
			? (isRu
				? u"Скачает AppImage с GitHub Releases, проверит SHA-256 и перезапустит."_q
				: u"Downloads AppImage from GitHub Releases, verifies SHA-256 and restarts."_q)
			: (isRu
				? u"Откроет страницу релиза на GitHub."_q
				: u"Opens the GitHub release page."_q);
		AddActionRow(weakWrap, title, desc, [=] {
			if (*updating) {
				return;
			}
			*updating = true;
			Ui::Toast::Show(isRu
				? u"Запуск обновления…"_q
				: u"Starting update…"_q);
			Novagram::Updater::ApplyUpdate(
				*latestInfo,
				[](int) {},
				[=](bool ok, QString msg) {
					*updating = false;
					Ui::Toast::Show(msg.isEmpty()
						? (ok ? u"OK"_q : u"Ошибка"_q)
						: msg);
				});
		});
		weakWrap->resizeToWidth(weakWrap->width());
	};
	const auto runCheck = [=,
			weakWrap = QPointer<Ui::VerticalLayout>(updateWrap)](bool manual) {
		Novagram::Updater::CheckForUpdates(
			Novagram::Updater::IsBetaChannel(),
			[=](Novagram::Updater::CheckResult res) {
				if (!res.ok) {
					if (manual) {
						Ui::Toast::Show((isRu
							? u"Ошибка проверки обновлений: "_q
							: u"Update check failed: "_q) + res.error);
					}
					return;
				}
				*latestInfo = res.info;
				if (weakWrap) {
					rebuildUpdateBtn();
				}
				if (manual) {
					Ui::Toast::Show(res.info.available
						? ((isRu
							? u"Доступно обновление: "_q
							: u"Update available: "_q) + res.info.tag)
						: (isRu
							? u"Установлена последняя версия"_q
							: u"Already up to date"_q));
				}
			});
	};
	AddActionRow(
		container,
		isRu ? u"Канал обновлений"_q : u"Update channel"_q,
		(Novagram::Updater::IsBetaChannel()
			? (isRu ? u"Тестовый (beta)"_q : u"Beta (test)"_q)
			: (isRu ? u"Стабильный"_q : u"Stable"_q))
			+ u" • "_q
			+ Novagram::Updater::InstallModeLabel(
				Novagram::Updater::DetectInstallMode(),
				isRu),
		[=] {
			const auto next = !Novagram::Updater::IsBetaChannel();
			Novagram::Updater::SetBetaChannel(next);
			Ui::Toast::Show(next
				? (isRu
					? u"Включён тестовый канал обновлений (beta)"_q
					: u"Switched to beta update channel"_q)
				: (isRu
					? u"Включён стабильный канал обновлений"_q
					: u"Switched to stable update channel"_q));
			runCheck(true);
		});
	AddActionRow(
		container,
		isRu ? u"Проверить обновления"_q : u"Check for updates"_q,
		isRu
			? u"Текущая версия: "_q + Novagram::BuildInfo::Version()
			: u"Current version: "_q + Novagram::BuildInfo::Version(),
		[=] { runCheck(true); });
	runCheck(false);

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container,
		rpl::single(isRu ? u"Доверие и версия"_q : u"Trust & version"_q));
	AddActionRow(
		container,
		isRu ? u"Проверка сборки"_q : u"Verify build"_q,
		isRu
			? u"Версия, коммит сборки, SHA-256 файла и отчёт."_q
			: u"Version, build commit, file SHA-256 and report."_q,
		[=] { ShowBuildTrustBox(controller); });
}

struct SettingsPageInfo {
	SettingsPage page = SettingsPage::General;
	QString title;
	QString subtitle;
	QString keywords;
	int glyph = 0;
};

std::vector<SettingsPageInfo> BuildSettingsPages(bool isRu) {
	return {
		{
			SettingsPage::General,
			isRu ? u"Основные"_q : u"General"_q,
			isRu
				? u"Профиль, папки, ссылки и поведение"_q
				: u"Profile, folders, links and behavior"_q,
			u"общие основные секунды числа округление телефон id dc ссылки бот папки счётчики вкладки внизу all chats все чаты черновики архив cjk пробелы отправка форматирование поиск загрузки скачивания download manager general seconds numbers phone links folders tabs bottom downloads drafts archive search formatting"_q,
			0,
		},
		{
			SettingsPage::ChatMedia,
			isRu ? u"Чат и медиа"_q : u"Chat & media"_q,
			isRu
				? u"Вид сообщений, голос, перевод и меню"_q
				: u"Message look, voice, translation and menus"_q,
			u"чат медиа пузыри скругление аватар превью спойлеры голос фильтр stt whisper расшифровка перевод translate deepl gpt реакции стикеры подарок истории stories скрыть истории ai ии кнопка ии опросы пересылки chat media bubbles avatars voice reactions stickers poll spoiler translation ai stories hide"_q,
			1,
		},
		{
			SettingsPage::Privacy,
			isRu ? u"Приватность и фильтры"_q : u"Privacy & filters"_q,
			isRu
				? u"Скриншоты, EXIF, подтверждения и фильтры"_q
				: u"Screenshots, EXIF, confirmations and filters"_q,
			u"приватность exif gps скриншот фильтры regex шаблоны сообщения безопасность звонки подтверждения privacy filters screenshot safety calls"_q,
			2,
		},
		{
			SettingsPage::Themes,
			isRu ? u"Темы"_q : u"Themes"_q,
			isRu
				? u"End4, Noctalia и встроенные темы"_q
				: u"End4, Noctalia and built-in themes"_q,
			u"темы тема оформление noctalia end4 material you amoled black neon catppuccin dracula gold amber themes theme appearance dark night"_q,
			3,
		},
		{
			SettingsPage::Appearance,
			isRu ? u"Вид и прокрутка"_q : u"Appearance & scroll"_q,
			isRu
				? u"Иконки, эффекты, анимации и скролл"_q
				: u"Icons, effects, animations and scrolling"_q,
			u"внешний вид иконки статус онлайн прокрутка scroll smooth колесо плавность классический интерфейс liquid glass blur анимации анимация ripple hover appearance icons status online scrolling wheel classic ui glass animations reduce motion"_q,
			4,
		},
		{
			SettingsPage::Network,
			isRu ? u"Сеть и прокси"_q : u"Network & proxy"_q,
			isRu
				? u"tg-ws-proxy, Cloudflare и экстренный прокси"_q
				: u"tg-ws-proxy, Cloudflare and fallback proxy"_q,
			u"сеть прокси proxy tg-ws-proxy websocket cloudflare cf worker порт dc карта лог экстренный network port map logs emergency"_q,
			5,
		},
		{
			SettingsPage::Sync,
			isRu ? u"Синхронизация и бэкап"_q : u"Sync & backup"_q,
			isRu
				? u"Телефон, буфер и сборка"_q
				: u"Phone, clipboard and build check"_q,
			u"синхронизация телефон qr экспорт импорт буфер backup резервная копия sync phone export import clipboard backup"_q,
			6,
		},
		{
			SettingsPage::ToS,
			isRu ? u"Вне правил Telegram"_q : u"Outside Telegram rules"_q,
			isRu
				? u"Призрак, удалённые и реклама"_q
				: u"Ghost mode, kept messages and ads"_q,
			u"вне правил telegram tos политика policy api terms риск опасные призрак ghost удалённые изменённые keep deleted edited adblock реклама protected защищённые копирование локальный premium outside rules risky"_q,
			7,
		},
	};
}

class SettingsShell final : public Ui::RpWidget {
public:
	SettingsShell(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		bool isRu,
		Fn<void()> onClose)
	: Ui::RpWidget(parent)
	, _controller(controller)
	, _isRu(isRu)
	, _onClose(std::move(onClose))
	, _pages(BuildSettingsPages(isRu)) {
		setAttribute(Qt::WA_OpaquePaintEvent);

		buildSearchCatalog();

		_search = Ui::CreateChild<Ui::InputField>(
			this,
			SettingsSearchFieldStyle(),
			Ui::InputField::Mode::SingleLine,
			rpl::single(_isRu ? u"Поиск настроек..."_q : u"Search settings..."_q));
		_search->show();
		_searchIcon = Ui::CreateChild<Ui::RpWidget>(_search);
		_searchIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
		_searchIcon->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(_searchIcon);
			auto hq = PainterHighQualityEnabler(p);
			const auto c = _search->hasFocus()
				? st::windowBgActive->c
				: st::windowSubTextFg->c;
			QPen pen(c, 1.6);
			pen.setCapStyle(Qt::RoundCap);
			p.setPen(pen);
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(QRectF(3.5, 3.5, 9.5, 9.5));
			p.drawLine(QPointF(11.6, 11.6), QPointF(15.2, 15.2));
		}, _searchIcon->lifetime());
		_searchIcon->resize(18, 18);
		_searchIcon->move(11, 9);
		_searchIcon->show();
		_searchIcon->raise();
		_search->changes() | rpl::on_next([=] {
			if (_suppressSearchOverlay) {
				return;
			}
			rebuildNav();
			updateSearchOverlay();
		}, _search->lifetime());
		_search->focusedChanges() | rpl::on_next([=](bool) {
			if (_searchIcon) {
				_searchIcon->update();
			}
			if (_suppressSearchOverlay) {
				return;
			}
			updateSearchOverlay();
		}, _search->lifetime());

		_nav = Ui::CreateChild<Ui::VerticalLayout>(this);
		_nav->show();

		_versionBtn = Ui::CreateChild<SettingsVersionButton>(
			this,
			u"NovaGram v"_q + Novagram::BuildInfo::Version(),
			[=] { ShowBuildTrustBox(_controller); });
		_versionBtn->show();

		_title = Ui::CreateChild<Ui::FlatLabel>(this, QString(), st::boxTitle);
		_title->show();
		_subtitle = Ui::CreateChild<Ui::FlatLabel>(
			this,
			QString(),
			st::boxDividerLabel);
		_subtitle->show();

		_closeBtn = Ui::CreateChild<SettingsCloseButton>(
			this,
			_isRu ? u"Закрыть"_q : u"Close"_q,
			[=] {
				if (_onClose) {
					_onClose();
				}
			});
		_closeBtn->show();

		_scroll = Ui::CreateChild<Ui::ScrollArea>(
			this,
			SettingsScrollStyle());
		_scroll->show();
		_scroll->sizeValue() | rpl::on_next([=](QSize) {
			updateScrollSize();
		}, _scroll->lifetime());

		_searchOverlay = Ui::CreateChild<SettingsSearchOverlay>(
			this,
			_registry.items(),
			[=](SettingsPage page) { return FindPage(page).title; },
			[=](const SettingsSearchItem &item) { jumpToSearchResult(item); },
			_isRu);
		_searchOverlay->hide();

		sizeValue() | rpl::on_next([=](QSize) {
			relayout();
		}, lifetime());

		rebuildNav();
		showPage(SettingsPage::General);
	}

protected:
	int resizeGetHeight(int newWidth) override {
		if (const auto w = _controller->window().widget()) {
			return std::clamp(
				w->height() - 100,
				kSettingsShellMinHeight,
				kSettingsShellMaxHeight);
		}
		return kSettingsShellDefaultHeight;
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto r = rect();
		p.fillRect(r, st::boxBg);
		p.fillRect(
			QRect(0, 0, kSettingsSidebarWidth, height()),
			st::windowBg);

		// Brand block.
		const QRectF logoRect(18, 20, 38, 38);
		const auto logo = QImage(Branding::LogoPath.utf16());
		if (!logo.isNull()) {
			const auto ratio = style::DevicePixelRatio();
			auto scaled = logo.scaled(
				int(logoRect.width() * ratio),
				int(logoRect.height() * ratio),
				Qt::KeepAspectRatio,
				Qt::SmoothTransformation);
			scaled.setDevicePixelRatio(ratio);
			p.save();
			QPainterPath clip;
			clip.addRoundedRect(logoRect, 12, 12);
			p.setClipPath(clip);
			p.drawImage(logoRect.topLeft(), scaled);
			p.restore();
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgActive);
			p.drawRoundedRect(logoRect, 12, 12);
			p.setPen(st::activeButtonFg);
			p.setFont(st::semiboldFont);
			p.drawText(logoRect, Qt::AlignCenter, u"N"_q);
		}
		p.setPen(st::windowFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(66, 18, kSettingsSidebarWidth - 78, 22),
			Qt::AlignVCenter | Qt::AlignLeft,
			u"NovaGram"_q);
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(66, 39, kSettingsSidebarWidth - 78, 18),
			Qt::AlignVCenter | Qt::AlignLeft,
			_isRu ? u"Настройки"_q : u"Settings"_q);

		// Right header badge.
		const auto info = FindPage(_currentPage);
		const QRectF badgeRect(
			kSettingsSidebarWidth + kContentMarginX,
			(kSettingsShellHeaderHeight - 40) / 2,
			40,
			40);
		const auto isToS = (info.page == SettingsPage::ToS);
		auto badgeColor = isToS
			? QColor(0xE0, 0x8A, 0x2B)
			: st::windowBgActive->c;
		auto badgeBg = badgeColor;
		badgeBg.setAlpha(32);
		p.setPen(Qt::NoPen);
		p.setBrush(badgeBg);
		p.drawRoundedRect(badgeRect, 11, 11);
		PaintSettingsGlyph(
			p,
			badgeRect.adjusted(9, 9, -9, -9),
			info.glyph,
			badgeColor);

		auto line = st::windowFg->c;
		line.setAlpha(20);
		p.setPen(QPen(line, 1));
		p.drawLine(kSettingsSidebarWidth, 0, kSettingsSidebarWidth, height());
		p.drawLine(
			kSettingsSidebarWidth,
			kSettingsShellHeaderHeight,
			width(),
			kSettingsShellHeaderHeight);
		p.drawLine(14, height() - 46, kSettingsSidebarWidth - 14, height() - 46);
		Q_UNUSED(e);
	}

private:
	const SettingsPageInfo &FindPage(SettingsPage page) const {
		for (const auto &info : _pages) {
			if (info.page == page) {
				return info;
			}
		}
		return _pages.front();
	}
	void fillPageContent(
			SettingsPage page,
			not_null<Ui::VerticalLayout*> container) {
		switch (page) {
		case SettingsPage::General:
			FillGeneral(container, _isRu, _controller);
			break;
		case SettingsPage::ChatMedia:
			FillChatAndMedia(_controller, container, _isRu);
			break;
		case SettingsPage::Privacy:
			FillPrivacyAndFilters(_controller, container, _isRu);
			break;
		case SettingsPage::Themes:
			FillThemes(_controller, container, _isRu);
			break;
		case SettingsPage::Appearance:
			FillAppearanceAndScroll(container, _isRu);
			break;
		case SettingsPage::Network:
			FillNetwork(_controller, container, _isRu);
			break;
		case SettingsPage::Sync:
			FillSyncAndBackup(_controller, container, _isRu);
			break;
		case SettingsPage::ToS:
			FillOutsideTelegram(_controller, container, _isRu);
			break;
		}
	}
	void buildSearchCatalog() {
		_registry.beginCatalog();
		gSettingsSearchRegistry = &_registry;
		for (const auto &info : _pages) {
			_registry.setPage(info.page);
			auto temp = object_ptr<Ui::VerticalLayout>(this);
			temp->add(object_ptr<Ui::FixedHeightWidget>(temp.data(), 10));
			fillPageContent(info.page, temp.data());
			temp->add(object_ptr<Ui::FixedHeightWidget>(temp.data(), 24));
		}
		gSettingsSearchRegistry = nullptr;
	}
	void updateSearchOverlay() {
		if (!_searchOverlay || !_search) {
			return;
		}
		const auto query = _search->getLastText().trimmed();
		if (!query.isEmpty() || _search->hasFocus()) {
			_searchOverlay->setQuery(query);
			_searchOverlay->show();
			_searchOverlay->raise();
		} else {
			_searchOverlay->hide();
		}
	}
	void jumpToSearchResult(const SettingsSearchItem &item) {
		_suppressSearchOverlay = true;
		if (_search) {
			_search->clearFocus();
			_search->clear();
		}
		_suppressSearchOverlay = false;
		if (_searchOverlay) {
			_searchOverlay->hide();
		}
		rebuildNav();
		showPage(item.page, item.key);
	}
	void scrollToSearchKey(const QString &key, int attempt = 0) {
		if (!_scroll || !_page) {
			return;
		}
		const auto widget = _registry.findWidget(key);
		if (!widget) {
			return;
		}
		if (widget->height() <= 0 && attempt < 2) {
			QTimer::singleShot(30, this, [=] {
				scrollToSearchKey(key, attempt + 1);
			});
			return;
		}
		const auto local = widget->mapTo(_page, QPoint(0, 0));
		_scroll->scrollToY(std::max(0, local.y() - 14));
	}
	void relayout() {
		const auto w = width();
		const auto h = height();
		if (w <= 0 || h <= 0) {
			return;
		}
		if (_search) {
			_search->setGeometry(
				14,
				76,
				kSettingsSidebarWidth - 28,
				36);
		}
		if (_nav) {
			const auto navWidth = kSettingsSidebarWidth - 20;
			_nav->setGeometry(
				10,
				126,
				navWidth,
				std::max(1, h - 126 - 56));
			_nav->resizeToWidth(navWidth);
		}
		if (_versionBtn) {
			_versionBtn->setGeometry(
				10,
				h - 38,
				kSettingsSidebarWidth - 20,
				30);
		}
		const auto rightX = kSettingsSidebarWidth;
		const auto textX = rightX + kContentMarginX + 52;
		const auto closeReserve = _closeBtn ? 52 : 0;
		const auto textWidth = std::max(
			1,
			w - textX - kContentMarginX - closeReserve);
		if (_title) {
			_title->resizeToWidth(textWidth);
		}
		if (_subtitle) {
			_subtitle->resizeToWidth(textWidth);
		}
		const auto blockHeight = (_title ? _title->height() : 0)
			+ 2
			+ (_subtitle ? _subtitle->height() : 0);
		const auto textTop = std::max(
			10,
			(kSettingsShellHeaderHeight - blockHeight) / 2);
		if (_title) {
			_title->moveToLeft(textX, textTop);
		}
		if (_subtitle) {
			_subtitle->moveToLeft(
				textX,
				textTop + (_title ? _title->height() : 0) + 2);
		}
		if (_closeBtn) {
			_closeBtn->move(
				w - kContentMarginX - _closeBtn->width(),
				(kSettingsShellHeaderHeight - _closeBtn->height()) / 2);
			_closeBtn->raise();
		}
		if (_scroll) {
			_scroll->setGeometry(
				rightX,
				kSettingsShellHeaderHeight + 1,
				std::max(1, w - rightX),
				std::max(1, h - kSettingsShellHeaderHeight - 1));
		}
		if (_searchOverlay) {
			_searchOverlay->setGeometry(
				rightX,
				0,
				std::max(1, w - rightX),
				h);
		}
		updateScrollSize();
	}
	void updateScrollSize() {
		if (!_scroll || !_page) {
			return;
		}
		const auto viewport = _scroll->viewport();
		const auto width = viewport
			? viewport->width()
			: _scroll->width();
		if (width > 0) {
			_page->resizeToWidth(std::max(1, width));
		}
	}
	void rebuildNav() {
		if (!_nav) {
			return;
		}
		_nav->clear();
		_navButtons.clear();
		const auto query = _search
			? _search->getLastText().trimmed().toLower()
			: QString();
		int shown = 0;
		for (const auto &info : _pages) {
			if (!query.isEmpty()) {
				const auto haystack = (info.title
					+ u' '
					+ info.subtitle
					+ u' '
					+ info.keywords).toLower();
				if (!haystack.contains(query)) {
					continue;
				}
			}
			const auto page = info.page;
			const auto button = _nav->add(
				object_ptr<SettingsNavButton>(
					_nav,
					page,
					info.glyph,
					info.title,
					page == _currentPage,
					[=] { showPage(page); }),
				style::margins(0, 2, 0, 0));
			_navButtons.push_back(button);
			++shown;
		}
		if (!shown) {
			_nav->add(
				object_ptr<Ui::FlatLabel>(
					_nav,
					_isRu ? u"Ничего не найдено"_q : u"Nothing found"_q,
					st::boxDividerLabel),
				style::margins(12, 14, 12, 14));
		}
		const auto navWidth = _nav->width() > 0
			? _nav->width()
			: (kSettingsSidebarWidth - 16);
		_nav->resizeToWidth(navWidth);
	}
	void showPage(SettingsPage page, const QString &scrollKey = QString()) {
		if (page == SettingsPage::ToS
			&& !OptionToSWarningAcknowledged.value()
			&& !_tosWarningShown) {
			_tosWarningShown = true;
			QPointer<SettingsShell> self(this);
			ShowToSWarningBox(
				_controller,
				_isRu,
				[self, page, scrollKey] {
					if (!self) {
						return;
					}
					self->_tosWarningShown = false;
					OptionToSWarningAcknowledged.set(true);
					Core::App().saveSettingsDelayed();
					self->showPage(page, scrollKey);
				},
				[self] {
					if (self) {
						self->_tosWarningShown = false;
					}
				});
			return;
		}
		if (_search && (!_search->getLastText().isEmpty() || _search->hasFocus())) {
			_suppressSearchOverlay = true;
			_search->clear();
			_search->clearFocus();
			_suppressSearchOverlay = false;
			if (_searchOverlay) {
				_searchOverlay->hide();
			}
			QTimer::singleShot(0, this, [=] { rebuildNav(); });
		}
		_currentPage = page;
		for (auto *button : _navButtons) {
			if (button) {
				button->setActive(button->page() == page);
			}
		}
		const auto &info = FindPage(page);
		if (_title) {
			_title->setText(info.title);
		}
		if (_subtitle) {
			_subtitle->setText(info.subtitle);
		}

		auto content = object_ptr<Ui::VerticalLayout>(_scroll);
		auto container = content.data();
		container->add(object_ptr<Ui::FixedHeightWidget>(container, 10));
		_registry.beginBind(page);
		gSettingsSearchRegistry = &_registry;
		fillPageContent(page, container);
		gSettingsSearchRegistry = nullptr;
		container->add(object_ptr<Ui::FixedHeightWidget>(container, 24));
		_page = _scroll->setOwnedWidget(std::move(content));
		_scroll->scrollToY(0);
		updateScrollSize();
		relayout();
		update();
		if (!scrollKey.isEmpty()) {
			QTimer::singleShot(0, this, [=] {
				scrollToSearchKey(scrollKey);
			});
		}
	}

	const not_null<Window::SessionController*> _controller;
	const bool _isRu = false;
	Fn<void()> _onClose;
	const std::vector<SettingsPageInfo> _pages;
	Ui::InputField *_search = nullptr;
	Ui::RpWidget *_searchIcon = nullptr;
	Ui::VerticalLayout *_nav = nullptr;
	SettingsVersionButton *_versionBtn = nullptr;
	Ui::FlatLabel *_title = nullptr;
	Ui::FlatLabel *_subtitle = nullptr;
	SettingsCloseButton *_closeBtn = nullptr;
	Ui::ScrollArea *_scroll = nullptr;
	SettingsSearchOverlay *_searchOverlay = nullptr;
	SettingsSearchRegistry _registry;
	QPointer<Ui::VerticalLayout> _page;
	std::vector<SettingsNavButton*> _navButtons;
	SettingsPage _currentPage = SettingsPage::General;
	bool _suppressSearchOverlay = false;
	bool _tosWarningShown = false;
};

} // namespace

void NovaGramSettingsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::GetInstance().id().startsWith(u"ru"_q);
	box->setStyle(SettingsLayerBoxStyle());
	box->setNoContentMargin(true);
	box->setWidth(kMainSettingsBoxWidth);

	const auto container = box->verticalLayout();
	container->add(
		object_ptr<SettingsShell>(
			container,
			controller,
			isRu,
			[=] { box->closeBox(); }),
		style::margins());
}

} // namespace Novagram
