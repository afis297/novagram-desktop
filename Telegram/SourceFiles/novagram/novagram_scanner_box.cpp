/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_scanner_box.h"
#include "novagram/novagram_scanner.h"

#include "boxes/abstract_box.h"
#include "lang/lang_keys.h"
#include "ui/layers/show.h"
#include "ui/rp_widget.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_layers.h"
#include "styles/style_boxes.h"
#include "styles/style_widgets.h"
#include "styles/style_dialogs.h"

#include <QtGui/QPainter>
#include <QtCore/QPointer>
#include <QtCore/QTime>

namespace Novagram::Scanner {
namespace {

constexpr auto kBoxWidth = 520;

const auto &ScannerInputFieldStyle() {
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

class ScannerBox final : public Ui::BoxContent {
public:
	ScannerBox(QWidget*);

protected:
	void prepare() override;

private:
	void updateStats();
	void toggleScan();
	void cleanDead();
	void addSource();
	void refreshSources();
	void appendLog(const QString &line);

	ScanStats _stats;
	bool _isRu = false;

	Ui::VerticalLayout *_content = nullptr;
	Ui::RpWidget *_statsCard = nullptr;
	Ui::RoundButton *_scanBtn = nullptr;
	Ui::RoundButton *_cleanBtn = nullptr;

	Ui::InputField *_sourceInput = nullptr;
	Ui::RoundButton *_addSourceBtn = nullptr;
	Ui::VerticalLayout *_sourcesLayout = nullptr;

	Ui::ScrollArea *_logScroll = nullptr;
	Ui::FlatLabel *_logLabel = nullptr;
	QString _logText;
};

ScannerBox::ScannerBox(QWidget*)
: _isRu(Lang::Id().startsWith(u"ru"_q)) {
}

void ScannerBox::prepare() {
	setTitle(_isRu ? u"Сканер MTProto прокси"_q : u"MTProto Proxy Scanner"_q);
	addButton(tr::lng_close(), [=] { closeBox(); });

	_content = setInnerWidget(object_ptr<Ui::VerticalLayout>(this));

	// Top padding
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 6));

	// Stats Dashboard Card
	_statsCard = _content->add(
		object_ptr<Ui::RpWidget>(_content),
		st::boxRowPadding);
	_statsCard->resize(kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right(), 76);

	_statsCard->paintRequest() | rpl::on_next([=] {
		QPainter p(_statsCard);
		p.setRenderHint(QPainter::Antialiasing);
		const auto r = _statsCard->rect();
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(r, 8, 8);

		const auto colW = r.width() / 4;
		const auto isScanning = Engine::Instance().isScanning();

		struct Metric {
			QString val;
			QString label;
			const style::color *valFg;
		};
		const Metric metrics[4] = {
			{ QString::number(_stats.totalProxies), _isRu ? u"Всего MTProto"_q : u"Total MTProto"_q, &st::windowFg },
			{ QString::number(_stats.scannerProxies), _isRu ? u"Сканер"_q : u"Scanner"_q, &st::windowActiveTextFg },
			{ QString::number(_stats.deadScannerProxies), _isRu ? u"Неактивных (>3д)"_q : u"Inactive (>3d)"_q, _stats.deadScannerProxies > 0 ? &st::boxTextFgError : &st::windowSubTextFg },
			{ QString::number(_stats.userProxies), _isRu ? u"Ручные (safe)"_q : u"User (safe)"_q, &st::windowFg },
		};

		for (int i = 0; i < 4; ++i) {
			const auto x = i * colW;
			p.setFont(st::semiboldFont);
			p.setPen(*metrics[i].valFg);
			p.drawText(QRect(x, 10, colW, 20), Qt::AlignCenter, metrics[i].val);

			p.setFont(st::normalFont);
			p.setPen(st::windowSubTextFg);
			p.drawText(QRect(x, 30, colW, 18), Qt::AlignCenter, metrics[i].label);
		}

		// Subtle divider line
		p.fillRect(14, 52, r.width() - 28, st::lineWidth, st::shadowFg);

		// Status text
		p.setFont(st::normalFont);
		p.setPen(isScanning ? st::windowActiveTextFg : st::windowSubTextFg);
		const auto statusStr = isScanning
			? (_isRu ? u"Сканирование источников в процессе..."_q : u"Scanning sources in progress..."_q)
			: (_isRu ? u"Готов к работе. Ручные прокси защищены от удаления."_q : u"Ready. User proxies are protected."_q);
		p.drawText(QRect(16, 54, r.width() - 32, 18), Qt::AlignLeft | Qt::AlignVCenter, statusStr);
	}, _statsCard->lifetime());

	// Action buttons row
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 12));
	const auto btnRow = _content->add(
		object_ptr<Ui::RpWidget>(_content),
		st::boxRowPadding);
	btnRow->resize(kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right(), 36);

	_scanBtn = Ui::CreateChild<Ui::RoundButton>(
		btnRow,
		rpl::single(_isRu ? u"Сканировать"_q : u"Start scan"_q),
		st::defaultBoxButton);
	_scanBtn->resizeToWidth(140);
	_scanBtn->setFullRadius(true);
	_scanBtn->setClickedCallback([=] { toggleScan(); });

	_cleanBtn = Ui::CreateChild<Ui::RoundButton>(
		btnRow,
		rpl::single(_isRu ? u"Очистить неактивные (>3 дн.)"_q : u"Clean inactive (>3 days)"_q),
		st::defaultBoxButton);
	_cleanBtn->resizeToWidth(230);
	_cleanBtn->setFullRadius(true);
	_cleanBtn->setClickedCallback([=] { cleanDead(); });

	btnRow->sizeValue() | rpl::on_next([=](QSize s) {
		_scanBtn->move(0, 0);
		_cleanBtn->move(_scanBtn->width() + 10, 0);
	}, btnRow->lifetime());

	// Sources Section
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 16));
	_content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu ? u"Источники списков MTProto"_q : u"MTProto proxy sources"_q,
			st::boxTitle),
		st::boxRowPadding);

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 8));
	const auto addRow = _content->add(
		object_ptr<Ui::RpWidget>(_content),
		st::boxRowPadding);
	addRow->resize(kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right(), 36);

	_sourceInput = Ui::CreateChild<Ui::InputField>(
		addRow,
		ScannerInputFieldStyle(),
		rpl::single(_isRu ? u"URL списка прокси (https://...)"_q : u"Proxy list URL (https://...)"_q));

	_addSourceBtn = Ui::CreateChild<Ui::RoundButton>(
		addRow,
		rpl::single(_isRu ? u"Добавить"_q : u"Add"_q),
		st::defaultBoxButton);
	_addSourceBtn->setFullRadius(true);
	_addSourceBtn->setClickedCallback([=] { addSource(); });
	_sourceInput->submits() | rpl::on_next([=] { addSource(); }, _sourceInput->lifetime());

	addRow->sizeValue() | rpl::on_next([=](QSize s) {
		const auto btnW = 92;
		_sourceInput->setGeometry(0, 0, std::max(0, s.width() - btnW - 8), s.height());
		_addSourceBtn->setGeometry(s.width() - btnW, 0, btnW, s.height());
	}, addRow->lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 6));
	_sourcesLayout = _content->add(
		object_ptr<Ui::VerticalLayout>(_content),
		st::boxRowPadding);
	refreshSources();

	// Log Section
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 16));
	_content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			_isRu ? u"Журнал работы"_q : u"Activity log"_q,
			st::boxTitle),
		st::boxRowPadding);

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 8));
	const auto logContainer = _content->add(
		object_ptr<Ui::RpWidget>(_content),
		st::boxRowPadding);
	logContainer->resize(kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right(), 130);

	logContainer->paintRequest() | rpl::on_next([=] {
		QPainter p(logContainer);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(logContainer->rect(), 6, 6);
	}, logContainer->lifetime());

	_logScroll = Ui::CreateChild<Ui::ScrollArea>(logContainer, st::boxScroll);
	_logLabel = _logScroll->setOwnedWidget(object_ptr<Ui::FlatLabel>(_logScroll, QString(), st::defaultFlatLabel));
	_logLabel->setSelectable(true);
	_logLabel->show();
	_logScroll->show();

	logContainer->sizeValue() | rpl::on_next([=](QSize s) {
		_logScroll->setGeometry(6, 6, std::max(0, s.width() - 12), std::max(0, s.height() - 12));
		if (_logLabel) {
			_logLabel->resizeToWidth(std::max(0, _logScroll->width() - 12));
		}
	}, logContainer->lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 12));

	appendLog(_isRu
		? u"Сканер готов. Нажмите «Сканировать» для запуска."_q
		: u"Scanner ready. Click \"Start scan\" to begin."_q);
	updateStats();
	setDimensionsToContent(kBoxWidth, _content);
}

void ScannerBox::refreshSources() {
	if (!_sourcesLayout) return;
	_sourcesLayout->clear();

	const auto sources = Engine::Instance().sources();
	const auto rowW = _sourcesLayout->width() > 0
		? _sourcesLayout->width()
		: (kBoxWidth - st::boxRowPadding.left() - st::boxRowPadding.right());

	for (const auto &src : sources) {
		auto row = _sourcesLayout->add(
			object_ptr<Ui::RpWidget>(_sourcesLayout),
			style::margins(0, 2, 0, 2));
		row->resize(rowW, 30);

		row->paintRequest() | rpl::on_next([=] {
			QPainter p(row);
			p.setRenderHint(QPainter::Antialiasing);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(row->rect(), 4, 4);
		}, row->lifetime());

		auto label = Ui::CreateChild<Ui::FlatLabel>(row, src, st::defaultFlatLabel);
		label->setSelectable(true);
		label->show();

		auto delBtn = Ui::CreateChild<Ui::LinkButton>(
			row,
			_isRu ? u"Удалить"_q : u"Remove"_q,
			st::defaultLinkButton);
		delBtn->setClickedCallback([=] {
			Engine::Instance().removeSource(src);
			refreshSources();
		});
		delBtn->show();

		row->sizeValue() | rpl::on_next([=](QSize s) {
			label->resizeToWidth(std::max(0, s.width() - 75));
			label->move(8, (s.height() - label->height()) / 2);
			delBtn->move(s.width() - 65, (s.height() - delBtn->height()) / 2);
		}, row->lifetime());
	}

	_sourcesLayout->resizeToWidth(rowW);
	if (_content) {
		_content->resizeToWidth(kBoxWidth);
		setDimensionsToContent(kBoxWidth, _content);
	}
}

void ScannerBox::appendLog(const QString &line) {
	if (!_logLabel || !_logScroll) return;
	const auto timeStr = QTime::currentTime().toString(u"hh:mm:ss"_q);
	_logText += (_logText.isEmpty() ? u""_q : u"\n"_q) + u"[%1] %2"_q.arg(timeStr, line);
	_logLabel->setText(_logText);
	_logLabel->resizeToWidth(std::max(0, _logScroll->width() - 12));
	_logScroll->scrollToY(_logLabel->height());
}

void ScannerBox::toggleScan() {
	if (Engine::Instance().isScanning()) {
		Engine::Instance().stopScan();
		appendLog(_isRu ? u"Сканирование остановлено."_q : u"Scan stopped."_q);
		updateStats();
		return;
	}

	appendLog(_isRu ? u"Запуск сканирования..."_q : u"Starting scan..."_q);
	const auto weak = QPointer<ScannerBox>(this);
	Engine::Instance().startScan(
		[weak](const QString &log) {
			if (weak) {
				weak->appendLog(log);
				weak->updateStats();
			}
		},
		[weak](int alive, int total) {
			if (weak) {
				weak->appendLog(
					weak->_isRu
						? u"Проверка завершена: %1 живых из %2 проверенных."_q.arg(alive).arg(total)
						: u"Scan done: %1 alive of %2 checked."_q.arg(alive).arg(total));
				weak->updateStats();
			}
		});
	updateStats();
}

void ScannerBox::cleanDead() {
	const auto deduped = DeduplicateProxies();
	const auto before = Engine::Instance().stats();
	PruneOldScannerProxies();
	const auto after = Engine::Instance().stats();
	const auto deleted = before.totalProxies - after.totalProxies;

	appendLog(
		_isRu
			? u"Очистка: удалено %1 неактивных сканерских прокси старше 3 дней, удалено дубликатов: %2 (ручных сохранено: %3)."_q.arg(deleted).arg(deduped).arg(after.userProxies)
			: u"Cleaned: removed %1 inactive proxies >3 days, removed duplicates: %2 (user protected: %3)."_q.arg(deleted).arg(deduped).arg(after.userProxies));
	updateStats();
}

void ScannerBox::addSource() {
	if (!_sourceInput) return;
	const auto url = _sourceInput->getLastText().trimmed();
	if (url.isEmpty()) return;

	if (Engine::Instance().addSource(url)) {
		_sourceInput->setText(QString());
		refreshSources();
		appendLog(_isRu ? u"Источник добавлен: %1"_q.arg(url) : u"Source added: %1"_q.arg(url));
	} else {
		appendLog(_isRu ? u"Не удалось добавить источник (уже существует или недействителен)."_q : u"Failed to add source."_q);
	}
}

void ScannerBox::updateStats() {
	_stats = Engine::Instance().stats();
	if (_statsCard) {
		_statsCard->update();
	}
	if (_scanBtn) {
		_scanBtn->setText(
			rpl::single(_stats.isScanning
				? (_isRu ? u"Остановить"_q : u"Stop scan"_q)
				: (_isRu ? u"Сканировать"_q : u"Start scan"_q)));
	}
}

} // namespace

void ShowScannerBox(std::shared_ptr<Ui::Show> show) {
	show->showBox(Box<ScannerBox>());
}

} // namespace Novagram::Scanner
