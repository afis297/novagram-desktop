/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_tags_box.h"
#include "novagram/novagram_tags.h"

#include "boxes/abstract_box.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "data/data_session.h"
#include "window/window_session_controller.h"
#include "mainwidget.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "qr/qr_generate.h"
#include "styles/style_layers.h"
#include "styles/style_boxes.h"
#include "styles/style_widgets.h"
#include "styles/style_dialogs.h"

#include <QtGui/QPainter>

namespace Novagram::Tags {
namespace {

constexpr auto kBoxWidth = 500;
constexpr auto kQrSize = 180;

const auto &TagsInputFieldStyle() {
	static const auto st = [] {
		auto result = st::dialogsFilter;
		result.textBg = st::filterInputInactiveBg;
		result.textBgActive = st::filterInputActiveBg;
		result.textFg = st::windowFg;
		result.textMargins = QMargins(14, 8, 14, 8);
		result.placeholderFg = st::windowSubTextFg;
		result.placeholderFgActive = st::windowSubTextFg;
		result.placeholderMargins = QMargins(14, 0, 14, 0);
		result.placeholderScale = 0.;
		result.placeholderShift = -50;
		result.placeholderFont = st::normalFont;
		result.border = 0;
		result.borderActive = 0;
		result.borderRadius = 8;
		result.heightMin = 36;
		return result;
	}();
	return st;
}

[[nodiscard]] QImage RenderQr(const QString &text) {
	const auto data = Qr::Encode(text, Qr::Redundancy::Quartile);
	const auto ratio = style::DevicePixelRatio();
	const auto pixel = std::max(kQrSize / std::max(data.size, 1), 1);
	auto image = Qr::Generate(data, pixel * ratio, Qt::black, Qt::white);
	image.setDevicePixelRatio(ratio);
	return image;
}

class EditMessageTagsBox final : public Ui::BoxContent {
public:
	EditMessageTagsBox(QWidget*, Window::SessionController *controller, MsgId msgId);
	EditMessageTagsBox(QWidget*, MsgId msgId);

protected:
	void prepare() override;

private:
	void refreshChips();
	void addCurrentTag();
	void save();

	Window::SessionController *_controller = nullptr;
	const MsgId _msgId;
	const bool _isRu = false;
	QStringList _tags;

	Ui::VerticalLayout *_content = nullptr;
	Ui::InputField *_input = nullptr;
	Ui::VerticalLayout *_chipsLayout = nullptr;
};

EditMessageTagsBox::EditMessageTagsBox(QWidget*, Window::SessionController *controller, MsgId msgId)
: _controller(controller)
, _msgId(msgId)
, _isRu(Lang::Id().startsWith(u"ru"_q))
, _tags(GetMessageTags(msgId)) {
}

EditMessageTagsBox::EditMessageTagsBox(QWidget*, MsgId msgId)
: _msgId(msgId)
, _isRu(Lang::Id().startsWith(u"ru"_q))
, _tags(GetMessageTags(msgId)) {
}

void EditMessageTagsBox::prepare() {
	setTitle(_isRu ? u"Метки сообщения"_q : u"Message tags"_q);
	addButton(rpl::single(_isRu ? u"Сохранить"_q : u"Save"_q), [=] { save(); });
	addButton(tr::lng_cancel(), [=] { closeBox(); });

	_content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::defaultScrollArea);
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 8));

	const auto addRow = _content->add(
		object_ptr<Ui::FixedHeightWidget>(_content, 38),
		st::boxRowPadding);

	_input = Ui::CreateChild<Ui::InputField>(
		addRow,
		TagsInputFieldStyle(),
		rpl::single(_isRu ? u"Новая метка..."_q : u"New tag..."_q));
	_input->show();

	const auto btnAdd = Ui::CreateChild<Ui::RoundButton>(
		addRow,
		rpl::single(_isRu ? u"Добавить"_q : u"Add"_q),
		st::defaultBoxButton);
	btnAdd->setFullRadius(true);
	btnAdd->show();
	btnAdd->setClickedCallback([=] { addCurrentTag(); });
	_input->submits() | rpl::on_next([=] { addCurrentTag(); }, _input->lifetime());

	addRow->sizeValue() | rpl::on_next([=](QSize s) {
		const auto btnW = 90;
		_input->setGeometry(0, 0, std::max(0, s.width() - btnW - 8), s.height());
		btnAdd->setGeometry(s.width() - btnW, 0, btnW, s.height());
	}, addRow->lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 12));
	_chipsLayout = _content->add(
		object_ptr<Ui::VerticalLayout>(_content),
		st::boxRowPadding);

	refreshChips();
	setDimensionsToContent(420, _content);
}

void EditMessageTagsBox::addCurrentTag() {
	if (!_input) return;
	auto tag = _input->getLastText().trimmed();
	if (tag.startsWith('#')) {
		tag = tag.mid(1).trimmed();
	}
	if (!tag.isEmpty() && !_tags.contains(tag, Qt::CaseInsensitive)) {
		_tags.append(tag);
		_input->setText(QString());
		refreshChips();
	}
}

void EditMessageTagsBox::refreshChips() {
	if (!_chipsLayout) return;
	_chipsLayout->clear();

	const auto rowW = 420 - st::boxRowPadding.left() - st::boxRowPadding.right();
	if (_tags.isEmpty()) {
		auto emptyLabel = _chipsLayout->add(
			object_ptr<Ui::FlatLabel>(
				_chipsLayout,
				_isRu ? u"Нет меток для этого сообщения."_q : u"No tags for this message."_q,
				st::defaultFlatLabel));
		emptyLabel->show();
		_chipsLayout->resizeToWidth(rowW);
		if (_content) {
			_content->resizeToWidth(420);
		}
		return;
	}

	for (const auto &t : _tags) {
		auto chip = _chipsLayout->add(
			object_ptr<Ui::FixedHeightWidget>(_chipsLayout, 32),
			style::margins(0, 3, 0, 3));
		chip->paintRequest() | rpl::on_next([=] {
			QPainter p(chip);
			p.setRenderHint(QPainter::Antialiasing);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(chip->rect(), 6, 6);
		}, chip->lifetime());

		auto label = Ui::CreateChild<Ui::FlatLabel>(chip, u"#%1"_q.arg(t), st::defaultFlatLabel);
		label->move(12, (32 - label->height()) / 2);
		label->show();

		auto removeBtn = Ui::CreateChild<Ui::LinkButton>(
			chip,
			_isRu ? u"Удалить"_q : u"Remove"_q,
			st::defaultLinkButton);
		removeBtn->setClickedCallback([=] {
			_tags.removeOne(t);
			refreshChips();
		});
		chip->sizeValue() | rpl::on_next([=](QSize s) {
			removeBtn->moveToRight(12, (s.height() - removeBtn->height()) / 2);
		}, chip->lifetime());
		removeBtn->show();
		chip->show();
	}
	_chipsLayout->resizeToWidth(rowW);
	if (_content) {
		_content->resizeToWidth(420);
	}
}

void EditMessageTagsBox::save() {
	SetMessageTags(_msgId, _tags);
	if (_controller) {
		if (const auto item = _controller->session().data().message(_controller->session().userPeerId(), _msgId)) {
			_controller->session().data().requestItemViewRefresh(item);
		} else if (const auto item = _controller->session().data().nonChannelMessage(_msgId)) {
			_controller->session().data().requestItemViewRefresh(item);
		}
	}
	closeBox();
}

class MainTagsBox final : public Ui::BoxContent {
public:
	MainTagsBox(QWidget*, Window::SessionController *controller);
	MainTagsBox(QWidget*);

protected:
	void prepare() override;

private:
	Window::SessionController *_controller = nullptr;
	const bool _isRu = false;
	Ui::VerticalLayout *_content = nullptr;
	Ui::FlatLabel *_statusLabel = nullptr;
};

MainTagsBox::MainTagsBox(QWidget*, Window::SessionController *controller)
: _controller(controller)
, _isRu(Lang::Id().startsWith(u"ru"_q)) {
}

MainTagsBox::MainTagsBox(QWidget*)
: _isRu(Lang::Id().startsWith(u"ru"_q)) {
}

void MainTagsBox::prepare() {
	setTitle(_isRu ? u"Синхронизация с телефоном"_q : u"Sync with Phone"_q);
	addButton(tr::lng_close(), [=] { closeBox(); });

	_content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::defaultScrollArea);
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 10));

	// Start server
	SyncServer::Instance().start();

	const auto qrSkip = 8;
	const auto qrFull = kQrSize + 2 * qrSkip;
	const auto cardW = kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right();
	const auto qrHolder = _content->add(
		object_ptr<Ui::FixedHeightWidget>(_content, qrFull + 12),
		st::boxRowPadding);
	const auto qrWidget = Ui::CreateChild<Ui::RpWidget>(qrHolder);
	qrWidget->setGeometry((cardW - qrFull) / 2, 6, qrFull, qrFull);
	qrWidget->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(qrWidget);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::white);
		p.drawRoundedRect(QRect(0, 0, qrFull, qrFull), 8, 8);
		const auto qrImg = RenderQr(SyncServer::Instance().pairingQrString());
		p.drawImage(QRect(qrSkip, qrSkip, kQrSize, kQrSize), qrImg);
	}, qrWidget->lifetime());
	qrWidget->show();

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 10));
	_content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu
				? u"Отсканируйте QR-код в мобильном клиенте: Настройки NovaGram, Синхронизация.\n\nIP: %1:%2\nСекрет: %3"_q
					.arg(SyncServer::Instance().localAddress())
					.arg(SyncServer::Instance().port())
					.arg(SyncServer::Instance().secret())
				: u"Scan this QR code in the mobile client: NovaGram Settings, Sync.\n\nIP: %1:%2\nSecret: %3"_q
					.arg(SyncServer::Instance().localAddress())
					.arg(SyncServer::Instance().port())
					.arg(SyncServer::Instance().secret()),
			st::boxLabel),
		st::boxRowPadding);

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 10));
	_statusLabel = _content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu ? u"Сервер синхронизации работает. Ждём подключение телефона."_q : u"Sync server is running. Waiting for the phone."_q,
			st::boxLabel),
		st::boxRowPadding);

	SyncServer::Instance().syncedEvents() | rpl::on_next([=](int count) {
		if (_statusLabel) {
			_statusLabel->setText(
				_isRu
					? u"Синхронизировано. Обновлено элементов: %1"_q.arg(count)
					: u"Synced. Updated items: %1"_q.arg(count));
		}
	}, lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 8));
	setDimensionsToContent(kBoxWidth, _content);
}

} // namespace

void ShowTagsBox(Window::SessionController *controller) {
	if (controller) {
		controller->uiShow()->showBox(Box<MainTagsBox>(controller));
	}
}

void ShowTagsBox(std::shared_ptr<Ui::Show> show) {
	show->showBox(Box<MainTagsBox>());
}

void ShowEditMessageTagsBox(Window::SessionController *controller, MsgId msgId) {
	if (controller) {
		controller->uiShow()->showBox(Box<EditMessageTagsBox>(controller, msgId));
	}
}

void ShowEditMessageTagsBox(std::shared_ptr<Ui::Show> show, MsgId msgId) {
	show->showBox(Box<EditMessageTagsBox>(msgId));
}

} // namespace Novagram::Tags
