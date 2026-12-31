/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_filters.h"

#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtGui/QPainter>
#include <QtCore/QRegularExpression>

namespace Novagram::Filters {
namespace {

constexpr auto kBoxWidth = 460;

class PatternsBox final : public Ui::BoxContent {
public:
	PatternsBox(QWidget*, Window::SessionController*);

protected:
	void prepare() override;

private:
	void save();

	Window::SessionController *_controller = nullptr;
	bool _isRu = false;
	Ui::InputField *_input = nullptr;
	Ui::FlatLabel *_hint = nullptr;
};

PatternsBox::PatternsBox(QWidget*, Window::SessionController *controller)
: _controller(controller)
, _isRu(Lang::Id().startsWith(u"ru"_q)) {
}

void PatternsBox::prepare() {
	setTitle(_isRu ? u"Шаблоны фильтров"_q : u"Filter patterns"_q);
	addButton(rpl::single(_isRu ? u"Сохранить"_q : u"Save"_q), [=] { save(); });
	addButton(tr::lng_cancel(), [=] { closeBox(); });

	const auto content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::defaultScrollArea);
	content->add(object_ptr<Ui::FixedHeightWidget>(content, 8));

	_hint = content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			_isRu
				? u"Одно правило на строку. Это регулярные выражения: «скидк|промокод» скроет оба слова."_q
				: u"One rule per line. These are regular expressions: \"discount|promo\" hides both words."_q,
			st::boxLabel),
		st::boxRowPadding);

	content->add(object_ptr<Ui::FixedHeightWidget>(content, 10));

	_input = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine,
			rpl::single(_isRu ? u"реклама\nпромокод"_q : u"spam\npromo"_q),
			Patterns().join('\n')),
		st::boxRowPadding);
	_input->setMinHeight(140);
	_input->setMaxHeight(260);

	setDimensionsToContent(kBoxWidth, content);
}

void PatternsBox::save() {
	const auto raw = _input ? _input->getLastText() : QString();
	auto list = QStringList();
	for (const auto &line : raw.split('\n')) {
		const auto trimmed = line.trimmed();
		if (trimmed.isEmpty()) {
			continue;
		}
		if (trimmed.size() > 512 || !QRegularExpression(trimmed).isValid()) {
			if (_controller) {
				_controller->showToast(_isRu
					? u"Некорректное выражение: %1"_q.arg(trimmed.left(40))
					: u"Invalid pattern: %1"_q.arg(trimmed.left(40)));
			}
			return;
		}
		list.append(trimmed);
	}
	SetPatterns(list);
	if (_controller) {
		_controller->showToast(_isRu
			? u"Шаблоны сохранены"_q
			: u"Patterns saved"_q);
	}
	closeBox();
}

} // namespace

void ShowPatternsBox(Window::SessionController *controller) {
	if (controller) {
		controller->uiShow()->showBox(Box<PatternsBox>(controller));
	}
}

} // namespace Novagram::Filters
