/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/novagram_add_server_box.h"

#include "core/file_utilities.h"
#include "info/channel_statistics/boosts/giveaway/boost_badge.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "ui/effects/ripple_animation.h"
#include "ui/image/image.h"
#include "ui/painter.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_intro.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"
#include "styles/style_dialogs.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryFile>

namespace {

constexpr auto kBoxWidth = 700;
constexpr auto kAvatarGap = 14;
constexpr auto kAddressSpinnerSize = 20;
constexpr auto kFetchDebounceMs = crl::time(500);

const auto &ServerInputFieldStyle() {
	static const auto st = [] {
		auto result = st::dialogsFilter;
		result.textBg = st::filterInputInactiveBg;
		result.textBgActive = st::filterInputActiveBg;
		result.textFg = st::windowFg;
		result.textMargins = QMargins(12, 8, 12, 8);
		result.placeholderFg = st::windowSubTextFg;
		result.placeholderFgActive = st::windowSubTextFg;
		result.placeholderMargins = QMargins(12, 0, 12, 0);
		result.placeholderScale = 0.;
		result.placeholderShift = -50;
		result.placeholderFont = st::normalFont;
		result.border = 0;
		result.borderActive = 0;
		result.borderRadius = 8;
		result.heightMin = 38;
		return result;
	}();
	return st;
}

const auto &ServerMultiLineFieldStyle() {
	static const auto st = [] {
		auto result = st::dialogsFilter;
		result.textBg = st::filterInputInactiveBg;
		result.textBgActive = st::filterInputActiveBg;
		result.textFg = st::windowFg;
		result.textMargins = QMargins(12, 8, 12, 8);
		result.placeholderFg = st::windowSubTextFg;
		result.placeholderFgActive = st::windowSubTextFg;
		result.placeholderMargins = QMargins(12, 0, 12, 0);
		result.placeholderScale = 0.;
		result.placeholderShift = -50;
		result.placeholderFont = st::normalFont;
		result.border = 0;
		result.borderActive = 0;
		result.borderRadius = 8;
		result.heightMin = 72;
		result.heightMax = 160;
		return result;
	}();
	return st;
}

// ── Avatar circle picker ──────────────────────────────────────────────────

class ServerLogoPicker final : public Ui::RippleButton {
public:
	ServerLogoPicker(
		QWidget *parent,
		not_null<const QImage*> preview,
		Fn<void()> choose);

	void refresh() { update(); }

private:
	void paintEvent(QPaintEvent *e) override;

	const QImage *_preview = nullptr;
};

ServerLogoPicker::ServerLogoPicker(
		QWidget *parent,
		not_null<const QImage*> preview,
		Fn<void()> choose)
: RippleButton(parent, st::defaultRippleAnimation)
, _preview(preview) {
	const auto sz = st::introServerAddLogoSize;
	resize(sz, sz);
	setClickedCallback(std::move(choose));
}

void ServerLogoPicker::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	PainterHighQualityEnabler hq(p);
	paintRipple(p, 0, 0);

	const auto sz = st::introServerAddLogoSize;
	p.setPen(Qt::NoPen);

	if (_preview->isNull()) {
		// Placeholder: neutral circle + "+" to invite the user to pick a photo.
		p.setBrush(st::windowBgOver);
		p.drawEllipse(0, 0, sz, sz);
		const auto arm = sz / 4;
		const auto cx = sz / 2;
		const auto cy = sz / 2;
		p.setPen(QPen(st::windowSubTextFg, 2, Qt::SolidLine, Qt::RoundCap));
		p.drawLine(cx - arm, cy, cx + arm, cy);
		p.drawLine(cx, cy - arm, cx, cy + arm);
	} else {
		p.setBrush(st::boxBg);
		p.drawEllipse(0, 0, sz, sz);
		p.setClipRegion(QRegion(0, 0, sz, sz, QRegion::Ellipse));
		const auto pixmap = QPixmap::fromImage(*_preview).scaled(
			sz, sz,
			Qt::KeepAspectRatioByExpanding,
			Qt::SmoothTransformation);
		p.drawPixmap((sz - pixmap.width()) / 2, (sz - pixmap.height()) / 2, pixmap);
	}
}

// ── Top row: [avatar] [name / description] ────────────────────────────────
// Floating placeholders inside InputField act as labels — no separate FlatLabel.

class AvatarNameDescRow final : public Ui::RpWidget {
public:
	AvatarNameDescRow(
		QWidget *parent,
		not_null<const QImage*> preview,
		Fn<void()> choose);

	[[nodiscard]] Ui::InputField *name() const { return _name; }
	[[nodiscard]] Ui::InputField *desc() const { return _desc; }
	void refreshPreview() { _picker->refresh(); }

protected:
	int resizeGetHeight(int newWidth) override;

private:
	ServerLogoPicker *_picker  = nullptr;
	Ui::FlatLabel    *_iconLbl = nullptr;
	Ui::InputField   *_name    = nullptr;
	Ui::InputField   *_desc    = nullptr;
};

AvatarNameDescRow::AvatarNameDescRow(
		QWidget *parent,
		not_null<const QImage*> preview,
		Fn<void()> choose)
: RpWidget(parent) {
	_picker = Ui::CreateChild<ServerLogoPicker>(this, preview, std::move(choose));
	const auto isRu = Lang::Id().startsWith(u"ru"_q);
	_iconLbl = Ui::CreateChild<Ui::FlatLabel>(
		this,
		isRu ? u"Иконка"_q : u"Icon"_q,
		st::introServerAddIconCaption);
	_name = Ui::CreateChild<Ui::InputField>(
		this,
		ServerInputFieldStyle(),
		tr::lng_novagram_server_name());
	_desc = Ui::CreateChild<Ui::InputField>(
		this,
		ServerInputFieldStyle(),
		tr::lng_novagram_server_description());
}

int AvatarNameDescRow::resizeGetHeight(int newWidth) {
	const auto sz = st::introServerAddLogoSize;
	const auto rightX = sz + kAvatarGap;
	const auto rightW = std::max(newWidth - rightX, 1);

	_name->resizeToWidth(rightW);
	_name->moveToLeft(rightX, 0);
	const auto descY = _name->height() + 8;
	_desc->resizeToWidth(rightW);
	_desc->moveToLeft(rightX, descY);
	const auto rightH = descY + _desc->height();

	_iconLbl->resizeToWidth(sz);
	const auto lblGap = 4;
	const auto lblH = _iconLbl->height();
	const auto leftH = sz + lblGap + lblH;
	const auto totalH = std::max(rightH, leftH);

	const auto leftTopY = (totalH - leftH) / 2;
	_picker->resize(sz, sz);
	_picker->moveToLeft(0, leftTopY);
	_iconLbl->moveToLeft(0, leftTopY + sz + lblGap);

	return totalH;
}

// ── Side-by-side radio buttons ────────────────────────────────────────────

class RadioTypeRow final : public Ui::RpWidget {
public:
	RadioTypeRow(
		QWidget *parent,
		std::shared_ptr<Ui::RadiobuttonGroup> group);

protected:
	int resizeGetHeight(int newWidth) override;

private:
	Ui::Radiobutton *_single = nullptr;
	Ui::Radiobutton *_multi  = nullptr;
};

RadioTypeRow::RadioTypeRow(
		QWidget *parent,
		std::shared_ptr<Ui::RadiobuttonGroup> group)
: RpWidget(parent) {
	const auto isRu = Lang::Id().startsWith(u"ru"_q);
	_single = Ui::CreateChild<Ui::Radiobutton>(
		this, group, 0, isRu ? u"Один сервер"_q : u"Single server"_q);
	_multi = Ui::CreateChild<Ui::Radiobutton>(
		this, group, 2, isRu ? u"Мульти-DC (Telegram)"_q : u"Multi-DC (Telegram)"_q);
}

int RadioTypeRow::resizeGetHeight(int newWidth) {
	const auto gap = 12;
	const auto half = std::max((newWidth - gap) / 2, 1);
	_single->resizeToWidth(half);
	_single->moveToLeft(0, 0);
	_multi->resizeToWidth(half);
	_multi->moveToLeft(half + gap, 0);
	return std::max(_single->height(), _multi->height());
}

// Splits "host:port" on the last colon (IPv6-literal-safe enough for our
// purposes -- this UI only ever targets IPv4/hostname backends). Returns
// port = 0 when the address has no ':' or a non-numeric tail.
[[nodiscard]] std::pair<QString, int> ParseAddress(const QString &address) {
	const auto colon = address.lastIndexOf(':');
	if (colon <= 0) {
		return { address, 0 };
	}
	return { address.left(colon).trimmed(), address.mid(colon + 1).trimmed().toInt() };
}

} // namespace

// ── AddServerBox ──────────────────────────────────────────────────────────

AddServerBox::AddServerBox(
	QWidget*,
	Fn<void(Novagram::Server)> done,
	Novagram::Server existing)
: _done(std::move(done))
, _content(this)
, _typeGroup(std::make_shared<Ui::RadiobuttonGroup>(0)) {

	_content->add(object_ptr<Ui::FixedHeightWidget>(
		_content,
		st::introServerAddSectionSkip));

	// ── avatar + name + description ──────────────────────────────────────
	const auto topRow = _content->add(
		object_ptr<AvatarNameDescRow>(
			_content,
			&_logoPreview,
			[=] { chooseLogo(); }),
		st::boxRowPadding);
	_refreshAvatar = [topRow] { topRow->refreshPreview(); };
	_name        = topRow->name();
	_description = topRow->desc();

	_content->add(object_ptr<Ui::FixedHeightWidget>(
		_content,
		st::introServerAddSectionSkip));

	// ── address (host:port) ──────────────────────────────────────────────
	_address = _content->add(
		object_ptr<Ui::InputField>(
			_content,
			ServerInputFieldStyle(),
			tr::lng_novagram_server_host_hint()),
		st::boxRowPadding);
	_addressSpinner = Info::Statistics::InfiniteRadialAnimationWidget(
		_address,
		kAddressSpinnerSize,
		&st::defaultInfiniteRadialAnimation);
	_addressSpinner->hide();
	_address->sizeValue(
	) | rpl::on_next([=](QSize size) {
		_addressSpinner->moveToRight(
			0,
			(size.height() - kAddressSpinnerSize) / 2,
			size.width());
	}, _address->lifetime());

	_content->add(object_ptr<Ui::FixedHeightWidget>(
		_content,
		st::introServerAddSectionSkip));

	// ── advanced (collapsed by default -- everything below only matters
	// for servers that don't serve their key/DC over /novagram/server-info,
	// or to override what auto-fetch filled in) ───────────────────────────
	const auto isRu = Lang::Id().startsWith(u"ru"_q);
	_advancedToggle = _content->add(
		object_ptr<Ui::LinkButton>(
			_content,
			isRu ? u"Дополнительно"_q : u"Advanced"_q,
			st::defaultLinkButton),
		st::boxRowPadding);
	_advancedToggle->setClickedCallback([=] { toggleAdvanced(); });

	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 6));

	_advancedWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	{
		const auto advanced = _advancedWrap->entity();

		// ── server type ─────────────────────────────────────────────────
		advanced->add(
			object_ptr<Ui::FlatLabel>(
				advanced,
				isRu ? u"Тип сервера"_q : u"Server type"_q,
				st::boxLabel),
			st::boxRowPadding);
		advanced->add(object_ptr<Ui::FixedHeightWidget>(advanced, 6));
		advanced->add(
			object_ptr<RadioTypeRow>(advanced, _typeGroup),
			st::boxRowPadding);

		advanced->add(object_ptr<Ui::FixedHeightWidget>(
			advanced,
			st::introServerAddSectionSkip / 2));

		// ── main DC (single-server only) ────────────────────────────────
		_mainDcWrap = advanced->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				advanced,
				object_ptr<Ui::VerticalLayout>(advanced)));
		{
			const auto inner = _mainDcWrap->entity();
			inner->add(
				object_ptr<Ui::FlatLabel>(
					inner,
					isRu ? u"Основной дата-центр"_q : u"Main data center"_q,
					st::boxLabel),
				st::boxRowPadding);
			_mainDcField = inner->add(
				object_ptr<Ui::InputField>(
					inner,
					ServerInputFieldStyle(),
					rpl::single(u"0 — авто, 1..5"_q),
					u"0"_q),
				st::boxRowPadding);
			inner->add(object_ptr<Ui::FixedHeightWidget>(
				inner,
				st::introServerAddSectionSkip / 2));
		}

		// ── RSA key ──────────────────────────────────────────────────────
		advanced->add(
			object_ptr<Ui::FlatLabel>(
				advanced,
				tr::lng_novagram_server_rsa_key(tr::now),
				st::boxLabel),
			st::boxRowPadding);
		advanced->add(
			object_ptr<Ui::FlatLabel>(
				advanced,
				isRu
					? u"Ключ RSA и DC не загружаются автоматически по HTTP. Вставьте ключ из доверенного источника."_q
					: u"RSA key and DC are not fetched automatically over HTTP. Paste the key from a trusted source."_q,
				st::boxDividerLabel),
			st::boxRowPadding);
		_rsaPublicKey = advanced->add(
			object_ptr<Ui::InputField>(
				advanced,
				ServerMultiLineFieldStyle(),
				Ui::InputField::Mode::MultiLine,
				tr::lng_novagram_server_rsa_key_hint()),
			st::boxRowPadding);
	}
	_advancedWrap->toggle(false, anim::type::instant);

	_content->add(object_ptr<Ui::FixedHeightWidget>(
		_content,
		st::introServerAddSectionSkip));

	// ── toggle main DC visibility ─────────────────────────────────────────
	_typeGroup->setChangedCallback([=](int value) {
		_mainDcWrap->toggle(value == 0, anim::type::normal);
	});

	// ── auto-fetch the cosmetic identity (name/description/icon) as the user
	// types the address (debounced), and on losing focus. Key and DC are never
	// auto-filled from this plain-HTTP endpoint. ───────────────────────────
	_address->changes(
	) | rpl::on_next([=] {
		_fetchDebounce.callOnce(kFetchDebounceMs);
	}, _address->lifetime());
	_fetchDebounce.setCallback([=] { fetchPublicKeyForAddress(); });
	_address->focusedChanges(
	) | rpl::filter([](bool focused) {
		return !focused;
	}) | rpl::on_next([=] {
		_fetchDebounce.cancel();
		fetchPublicKeyForAddress();
	}, lifetime());

	// ── pre-fill when editing an existing server, or when opened from an
	// owpg://addserver link carrying a server's details but no id yet (that
	// case must still populate the fields, just not enter editing mode --
	// _editingId only gets set below when id is actually non-empty, so
	// save() correctly goes through AddCustomServer, not UpdateCustomServer
	// against an id nothing in the stored list has). ─────────────────────
	if (!existing.host.isEmpty()) {
		_editingId = existing.id;
		_name->setText(existing.name);
		_description->setText(existing.description);
		_address->setText(existing.port > 0
			? existing.host + ':' + QString::number(existing.port)
			: existing.host);
		_typeGroup->setValue(existing.multiDc ? 2 : 0);
		if (existing.mainDcId > 0) {
			_mainDcField->setText(QString::number(existing.mainDcId));
		}
		_rsaPublicKey->setText(existing.rsaPublicKey);
		_mainDcWrap->toggle(!existing.multiDc, anim::type::instant);
		// Show what's already configured instead of hiding it behind a
		// click -- Advanced only collapses by default for the new-server,
		// auto-fetch-does-everything case.
		toggleAdvanced();
		// An owpg://addserver link only has to carry host+port -- an
		// Novagram server answers with its own name/description/key/DC on
		// request (the same discovery an address typed by hand triggers, see
		// fetchPublicKeyForAddress), so a link for one of our own servers
		// can stay short. A non-Novagram/custom backend that doesn't
		// implement that discovery endpoint needs the key spelled out in
		// the link itself instead -- existing.rsaPublicKey is then already
		// non-empty here, so no fetch is triggered and the link's own value
		// is kept as-is.
		if (existing.rsaPublicKey.isEmpty()) {
			fetchPublicKeyForAddress();
		}
	}
}

void AddServerBox::prepare() {
	setTitle(_editingId.isEmpty()
		? tr::lng_novagram_server_add_title()
		: tr::lng_novagram_server_edit_title());
	addButton(tr::lng_settings_save(), [=] { save(); });
	addButton(tr::lng_cancel(), [=] { closeBox(); });
	setDimensionsToContent(kBoxWidth, _content);
}

void AddServerBox::setInnerFocus() {
	if (_name) {
		_name->setFocusFast();
	}
}

void AddServerBox::chooseLogo() {
	const auto callback = [=](FileDialog::OpenResult &&result) {
		if (result.paths.isEmpty()) {
			return;
		}
		auto image = Images::Read({
			.path = result.paths.front(),
			.forceOpaque = true,
		}).image;
		if (image.isNull()) {
			Ui::Toast::Show(tr::lng_novagram_server_logo_invalid(tr::now));
			return;
		}
		_logoSourcePath = result.paths.front();
		_logoPreview = std::move(image);
		if (_refreshAvatar) {
			_refreshAvatar();
		}
	};
	FileDialog::GetOpenPath(
		this,
		tr::lng_novagram_server_logo_choose(tr::now),
		FileDialog::ImagesFilter(),
		crl::guard(this, callback));
}

void AddServerBox::toggleAdvanced() {
	_advancedExpanded = !_advancedExpanded;
	_advancedWrap->toggle(_advancedExpanded, anim::type::normal);
	const auto isRu = Lang::Id().startsWith(u"ru"_q);
	_advancedToggle->setText(_advancedExpanded
		? (isRu ? u"Скрыть"_q : u"Hide advanced"_q)
		: (isRu ? u"Дополнительно"_q : u"Advanced"_q));
}

void AddServerBox::fetchPublicKeyForAddress() {
	const auto address = _address->getLastText().trimmed();
	if (address.isEmpty() || address == _lastFetchedAddress) {
		return;
	}
	const auto [host, port] = ParseAddress(address);
	if (host.isEmpty() || port <= 0) {
		return;
	}
	_lastFetchedAddress = address;
	_addressSpinner->show();
	Novagram::FetchServerInfo(host, port, crl::guard(this, [=](
			std::optional<Novagram::ServerInfoFetchResult> result) {
		_addressSpinner->hide();
		if (!result || _lastFetchedAddress != address) {
			return;
		}
		// Cosmetic fields only: RSA key and DC arrived over plain HTTP, so they
		// are never trusted or auto-filled. The user pastes the key by hand.
		if (!result->name.isEmpty()) {
			_name->setText(result->name);
		}
		if (!result->description.isEmpty()) {
			_description->setText(result->description);
		}
		if (result->hasIcon) {
			Novagram::FetchServerIcon(host, port, crl::guard(this, [=](
					QByteArray data) {
				if (_lastFetchedAddress != address) {
					return;
				}
				applyFetchedIcon(data);
			}));
		}
	}));
}

void AddServerBox::applyFetchedIcon(const QByteArray &data) {
	if (data.isEmpty()) {
		return;
	}
	const auto tempPrefix = QDir::tempPath() + u"/novagram-server-icon-"_q;
	auto file = QTemporaryFile(tempPrefix + u"XXXXXX"_q);
	file.setAutoRemove(false);
	if (!file.open() || file.write(data) < 0) {
		return;
	}
	file.close();
	const auto path = file.fileName();
	auto image = Images::Read({ .path = path, .forceOpaque = true }).image;
	if (image.isNull()) {
		QFile::remove(path);
		return;
	}
	if (_logoSourcePath.startsWith(tempPrefix)) {
		QFile::remove(_logoSourcePath);
	}
	// Always overwrite, same as the RSA key/DC/name/description above -- the
	// server answering is the source of truth even if the user already
	// picked a local file via chooseLogo().
	_logoSourcePath = path;
	_logoPreview = std::move(image);
	if (_refreshAvatar) {
		_refreshAvatar();
	}
}

void AddServerBox::save() {
	const auto name = _name->getLastText().trimmed();
	const auto address = _address->getLastText().trimmed();
	const auto [host, port] = ParseAddress(address);
	const auto rsaPublicKey = _rsaPublicKey->getLastText().trimmed();
	const auto description = _description->getLastText().trimmed();
	const auto multiDc = (_typeGroup->current() == 2);
	auto mainDcId = 0;
	if (!multiDc && _mainDcField) {
		const auto rawMainDc = _mainDcField->getLastText().trimmed();
		if (!rawMainDc.isEmpty()) {
			bool ok = false;
			mainDcId = rawMainDc.toInt(&ok);
			if (!ok || mainDcId < 0 || mainDcId > 5) {
				Ui::Toast::Show(tr::lng_novagram_server_invalid(tr::now));
				_mainDcField->setFocusFast();
				return;
			}
		}
	}

	if (name.isEmpty()) {
		Ui::Toast::Show(tr::lng_novagram_server_invalid(tr::now));
		_name->setFocusFast();
		return;
	}
	if (host.isEmpty() || port <= 0 || port > 65535) {
		Ui::Toast::Show(tr::lng_novagram_server_invalid(tr::now));
		_address->setFocusFast();
		return;
	}
	if (!Novagram::IsValidRsaPublicKeyPem(rsaPublicKey)) {
		Ui::Toast::Show(tr::lng_novagram_server_rsa_key_invalid(tr::now));
		_rsaPublicKey->setFocusFast();
		return;
	}

	// Editing updates the existing row in place -- NOT delete + re-add, which
	// would mint a fresh id and silently break every account already
	// pointed at this server (see UpdateCustomServer's doc comment).
	const auto server = _editingId.isEmpty()
		? Novagram::AddCustomServer(
			name,
			host,
			port,
			description,
			rsaPublicKey,
			_logoSourcePath,
			multiDc,
			mainDcId)
		: Novagram::UpdateCustomServer(
			_editingId,
			name,
			host,
			port,
			description,
			rsaPublicKey,
			_logoSourcePath,
			multiDc,
			mainDcId);
	if (server) {
		if (_logoSourcePath.startsWith(QDir::tempPath() + u"/novagram-server-icon-"_q)) {
			QFile::remove(_logoSourcePath);
			_logoSourcePath.clear();
		}
		if (_done) {
			_done(*server);
		}
		closeBox();
	} else {
		Ui::Toast::Show(tr::lng_novagram_server_invalid(tr::now));
	}
}

AddServerBox::~AddServerBox() {
	if (_logoSourcePath.startsWith(QDir::tempPath() + u"/novagram-server-icon-"_q)) {
		QFile::remove(_logoSourcePath);
	}
}
