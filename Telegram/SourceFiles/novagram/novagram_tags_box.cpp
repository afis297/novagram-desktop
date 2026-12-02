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
	void refreshTagList();

	Window::SessionController *_controller = nullptr;
	const bool _isRu = false;
	Ui::VerticalLayout *_content = nullptr;
	Ui::VerticalLayout *_tagsListLayout = nullptr;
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
	setTitle(_isRu ? u"Локальные теги и синхронизация"_q : u"Local tags & sync"_q);
	addButton(tr::lng_close(), [=] { closeBox(); });

	_content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::defaultScrollArea);
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 6));

	// Wi-Fi Sync card
	const auto syncCard = _content->add(
		object_ptr<Ui::FixedHeightWidget>(_content, kQrSize + 76),
		st::boxRowPadding);
	const auto cardW = kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right();

	syncCard->paintRequest() | rpl::on_next([=] {
		QPainter p(syncCard);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(syncCard->rect(), 8, 8);
	}, syncCard->lifetime());

	// Start server
	SyncServer::Instance().start();

	const auto qrSkip = 8;
	const auto qrFull = kQrSize + 2 * qrSkip;
	const auto qrWidget = Ui::CreateChild<Ui::RpWidget>(syncCard);
	qrWidget->setGeometry((cardW - qrFull) / 2, 10, qrFull, qrFull);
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

	const auto infoLabel = Ui::CreateChild<Ui::FlatLabel>(
		syncCard,
		_isRu
			? u"Отсканируйте QR-код в мобильном клиенте для синхронизации без серверов Telegram.\nIP: <b>%1:%2</b>"_q
				.arg(SyncServer::Instance().localAddress())
				.arg(SyncServer::Instance().port())
			: u"Scan QR code in mobile client to sync without Telegram servers.\nIP: <b>%1:%2</b>"_q
				.arg(SyncServer::Instance().localAddress())
				.arg(SyncServer::Instance().port()),
		st::defaultFlatLabel);
	infoLabel->resizeToWidth(cardW - 20);
	infoLabel->move(10, kQrSize + 16);
	infoLabel->show();

	_statusLabel = _content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu ? u"Wi-Fi сервер активен. Ожидание подключения телефона..."_q : u"Wi-Fi sync server active. Waiting for mobile..."_q,
			st::boxLabel),
		st::boxRowPadding);

	SyncServer::Instance().syncedEvents() | rpl::on_next([=](int count) {
		if (_statusLabel) {
			_statusLabel->setText(
				_isRu
					? u"Синхронизировано меток: %1 (обновлено)"_q.arg(count)
					: u"Tags synced: %1 (updated)"_q.arg(count));
		}
		refreshTagList();
	}, lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 14));
	_content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu ? u"Сохранённые метки в Избранном"_q : u"Saved local tags"_q,
			st::boxTitle),
		st::boxRowPadding);

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 6));
	_tagsListLayout = _content->add(
		object_ptr<Ui::VerticalLayout>(_content),
		st::boxRowPadding);

	refreshTagList();
	setDimensionsToContent(kBoxWidth, _content);
}

void MainTagsBox::refreshTagList() {
	if (!_tagsListLayout) return;
	_tagsListLayout->clear();

	const auto tags = GetAllTags();
	const auto rowW = kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right();

	if (tags.empty()) {
		auto empty = _tagsListLayout->add(
			object_ptr<Ui::FlatLabel>(
				_tagsListLayout,
				_isRu ? u"Список пуст. Добавьте метку через контекстное меню сообщения в Избранном."_q : u"No tags yet. Add tags via message context menu in Saved Messages."_q,
				st::defaultFlatLabel));
		empty->show();
		_tagsListLayout->resizeToWidth(rowW);
		if (_content) {
			_content->resizeToWidth(kBoxWidth);
		}
		return;
	}

	for (const auto &t : tags) {
		auto row = _tagsListLayout->add(
			object_ptr<Ui::FixedHeightWidget>(_tagsListLayout, 32),
			style::margins(0, 2, 0, 2));
		row->paintRequest() | rpl::on_next([=] {
			QPainter p(row);
			p.setRenderHint(QPainter::Antialiasing);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(row->rect(), 4, 4);
		}, row->lifetime());

		auto label = Ui::CreateChild<Ui::FlatLabel>(
			row,
			u"#%1  (%2)"_q.arg(t.name).arg(t.count),
			st::defaultFlatLabel);
		label->move(10, (32 - label->height()) / 2);
		label->show();

		auto btn = Ui::CreateChild<Ui::AbstractButton>(row);
		btn->setGeometry(0, 0, rowW, 32);
		btn->setClickedCallback([=] {
			if (_controller) {
				_controller->content()->searchMessages(
					u"#"_q + t.name,
					_controller->session().data().history(_controller->session().userPeerId()));
			}
			closeBox();
		});
		btn->show();

		row->show();
	}
	_tagsListLayout->resizeToWidth(rowW);
	if (_content) {
		_content->resizeToWidth(kBoxWidth);
	}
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
