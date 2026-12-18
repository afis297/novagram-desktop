/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "novagram/novagram_e2ee_box.h"

#include "novagram/novagram_e2ee.h"

#include "boxes/abstract_box.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/boxes/confirm_box.h"
#include "ui/rp_widget.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "qr/qr_generate.h"
#include "styles/style_intro.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "styles/style_boxes.h"
#include "styles/style_dialogs.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Novagram::E2ee {
namespace {

constexpr auto kBoxWidth = 560;

const auto &E2eeInputFieldStyle() {
	static const auto st = [] {
		auto result = st::dialogsFilter;
		result.textBg = st::filterInputInactiveBg;
		result.textBgActive = st::filterInputActiveBg;
		result.textFg = st::windowFg;
		result.textMargins = QMargins(14, 10, 14, 10);
		result.placeholderFg = st::windowSubTextFg;
		result.placeholderFgActive = st::windowSubTextFg;
		result.placeholderMargins = QMargins(14, 0, 14, 0);
		result.placeholderScale = 0.;
		result.placeholderShift = -50;
		result.placeholderFont = st::normalFont;
		result.border = 0;
		result.borderActive = 0;
		result.borderRadius = 10;
		result.heightMin = 42;
		return result;
	}();
	return st;
}

[[nodiscard]] QImage RenderQr(const QString &text) {
	const auto data = Qr::Encode(text, Qr::Redundancy::Quartile);
	const auto ratio = style::DevicePixelRatio();
	const auto pixel = std::max(
		st::passkeyCableQrSize / std::max(data.size, 1),
		1);
	auto image = Qr::Generate(data, pixel * ratio, Qt::black, Qt::white);
	image.setDevicePixelRatio(ratio);
	return image;
}

class SetupBox final : public Ui::BoxContent {
public:
	SetupBox(QWidget*, not_null<Main::Session*> session, PeerId peer);

protected:
	void prepare() override;

private:
	[[nodiscard]] QString PeerName() const;
	void refresh();
	void createInvite();
	void acceptCode();
	void forget();

	const not_null<Main::Session*> _session;
	const PeerId _peer;
	object_ptr<Ui::VerticalLayout> _content;

	Ui::FlatLabel *_status = nullptr;
	Ui::SlideWrap<Ui::VerticalLayout> *_createWrap = nullptr;
	Ui::RoundButton *_create = nullptr;

	Ui::SlideWrap<Ui::VerticalLayout> *_inviteWrap = nullptr;
	Ui::FlatLabel *_inviteCode = nullptr;
	Ui::RpWidget *_qr = nullptr;
	Ui::RoundButton *_copyInvite = nullptr;

	Ui::SlideWrap<Ui::VerticalLayout> *_replyWrap = nullptr;
	Ui::FlatLabel *_replyCode = nullptr;
	Ui::RoundButton *_copyReply = nullptr;

	Ui::SlideWrap<Ui::VerticalLayout> *_acceptWrap = nullptr;
	Ui::InputField *_input = nullptr;
	Ui::RoundButton *_accept = nullptr;

	Ui::SlideWrap<Ui::VerticalLayout> *_readyWrap = nullptr;
	Ui::FlatLabel *_fingerprintEmoji = nullptr;
	Ui::FlatLabel *_fingerprintText = nullptr;
	Ui::RoundButton *_toggle = nullptr;
	Ui::RoundButton *_forget = nullptr;

	QString _invite;
	QString _reply;

};

SetupBox::SetupBox(
	QWidget*,
	not_null<Main::Session*> session,
	PeerId peer)
: _session(session)
, _peer(peer)
, _content(this) {
}

QString SetupBox::PeerName() const {
	return _session->data().peer(_peer)->name();
}

void SetupBox::prepare() {
	setTitle(tr::lng_owp_e2ee_title());

	_status = _content->add(
		object_ptr<Ui::FlatLabel>(
			_content,
			rpl::single(QString()),
			st::boxLabel),
		st::boxRowPadding);

	_createWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	_create = _createWrap->entity()->add(
		object_ptr<Ui::RoundButton>(
			_createWrap->entity(),
			tr::lng_owp_e2ee_create(),
			st::defaultBoxButton),
		st::boxRowPadding);
	_create->setFullRadius(true);
	_create->setClickedCallback([=] { createInvite(); });

	_inviteWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	{
		const auto inner = _inviteWrap->entity();
		inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				tr::lng_owp_e2ee_invite_about(tr::now, lt_user, PeerName()),
				st::boxLabel),
			st::boxRowPadding);
		_inviteCode = inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				rpl::single(QString()),
				st::boxLabel),
			st::boxRowPadding);
		_inviteCode->setSelectable(true);
		const auto skip = st::introQrBackgroundSkip;
		const auto radius = st::introQrBackgroundRadius;
		const auto full = st::passkeyCableQrSize + 2 * skip;
		_qr = inner->add(
			object_ptr<Ui::RpWidget>(inner),
			style::margins(
				st::boxRowPadding.left(),
				st::boxLittleSkip,
				st::boxRowPadding.right(),
				st::boxLittleSkip));
		_qr->resize(full, full);
		_qr->paintRequest(
		) | rpl::on_next([=] {
			if (_invite.isEmpty()) {
				return;
			}
			auto p = QPainter(_qr);
			auto hq = PainterHighQualityEnabler(p);
			const auto x = (_qr->width() - full) / 2;
			p.setPen(Qt::NoPen);
			p.setBrush(Qt::white);
			p.drawRoundedRect(
				QRect(x, 0, full, full),
				radius,
				radius);
			const auto image = RenderQr(_invite);
			p.drawImage(x + skip, skip, image);
		}, _qr->lifetime());
		_copyInvite = inner->add(
			object_ptr<Ui::RoundButton>(
				inner,
				tr::lng_owp_e2ee_copy(),
				st::defaultBoxButton),
			st::boxRowPadding);
		_copyInvite->setFullRadius(true);
		_copyInvite->setClickedCallback([=] {
			if (!_invite.isEmpty()) {
				QGuiApplication::clipboard()->setText(_invite);
				Ui::Toast::Show(tr::lng_owp_e2ee_copied(tr::now));
			}
		});
	}

	_replyWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	{
		const auto inner = _replyWrap->entity();
		inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				tr::lng_owp_e2ee_reply_about(tr::now, lt_user, PeerName()),
				st::boxLabel),
			st::boxRowPadding);
		_replyCode = inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				rpl::single(QString()),
				st::boxLabel),
			st::boxRowPadding);
		_replyCode->setSelectable(true);
		_copyReply = inner->add(
			object_ptr<Ui::RoundButton>(
				inner,
				tr::lng_owp_e2ee_copy(),
				st::defaultBoxButton),
			st::boxRowPadding);
		_copyReply->setFullRadius(true);
		_copyReply->setClickedCallback([=] {
			if (!_reply.isEmpty()) {
				QGuiApplication::clipboard()->setText(_reply);
				Ui::Toast::Show(tr::lng_owp_e2ee_copied(tr::now));
			}
		});
	}

	_acceptWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	{
		const auto inner = _acceptWrap->entity();
		inner->add(
			object_ptr<Ui::FixedHeightWidget>(
				inner,
				st::boxLittleSkip));
		_input = inner->add(
			object_ptr<Ui::InputField>(
				inner,
				E2eeInputFieldStyle(),
				tr::lng_owp_e2ee_code_hint()),
			st::boxRowPadding);
		inner->add(
			object_ptr<Ui::FixedHeightWidget>(
				inner,
				st::boxLittleSkip));
		_accept = inner->add(
			object_ptr<Ui::RoundButton>(
				inner,
				tr::lng_owp_e2ee_accept(),
				st::defaultBoxButton),
			st::boxRowPadding);
		_accept->setFullRadius(true);
		_accept->setClickedCallback([=] { acceptCode(); });
	}

	_readyWrap = _content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			_content,
			object_ptr<Ui::VerticalLayout>(_content)));
	{
		const auto inner = _readyWrap->entity();
		_fingerprintEmoji = inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				rpl::single(QString()),
				st::boxLabel),
			st::boxRowPadding);
		_fingerprintText = inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				rpl::single(QString()),
				st::boxLabel),
			st::boxRowPadding);
		_fingerprintText->setSelectable(true);
		inner->add(
			object_ptr<Ui::FlatLabel>(
				inner,
				tr::lng_owp_e2ee_fingerprint_about(tr::now, lt_user, PeerName()),
				st::boxLabel),
			st::boxRowPadding);
		_toggle = inner->add(
			object_ptr<Ui::RoundButton>(
				inner,
				rpl::single(QString()),
				st::defaultBoxButton),
			st::boxRowPadding);
		_toggle->setFullRadius(true);
		_toggle->setClickedCallback([=] {
			if (!IsVerified(_session, _peer)) {
				SetVerified(_session, _peer, true);
			} else {
				const auto enabled = IsEnabled(_session, _peer);
				SetEnabled(_session, _peer, !enabled);
			}
			refresh();
		});
		_forget = inner->add(
			object_ptr<Ui::RoundButton>(
				inner,
				tr::lng_owp_e2ee_forget(),
				st::attentionBoxButton),
			st::boxRowPadding);
		_forget->setFullRadius(true);
		_forget->setClickedCallback([=] { forget(); });
	}

	addButton(tr::lng_close(), [=] { closeBox(); });
	setDimensionsToContent(kBoxWidth, _content);
	refresh();
}

void SetupBox::refresh() {
	const auto state = PeerState(_session, _peer);
	const auto name = PeerName();
	if (state == State::Ready) {
		_status->setText(tr::lng_owp_e2ee_status_ready(tr::now));
	} else if (state == State::Pending) {
		_status->setText(tr::lng_owp_e2ee_status_pending(
			tr::now,
			lt_user,
			name));
	} else {
		_status->setText(tr::lng_owp_e2ee_status_none(
			tr::now,
			lt_user,
			name));
	}

	_createWrap->toggle(state == State::None, anim::type::normal);
	if (state == State::Pending) {
		if (_invite.isEmpty()) {
			_invite = CreateInvite(_session, _peer);
		}
		_inviteCode->setText(_invite);
		_qr->update();
	}
	_inviteWrap->toggle(state == State::Pending, anim::type::normal);

	const auto reply = (state == State::None)
		? QString()
		: ReplyCode(_session, _peer);
	const auto showReply = !reply.isEmpty() && IsInvited(_session, _peer);
	if (showReply) {
		_reply = reply;
		_replyCode->setText(_reply);
	}
	_replyWrap->toggle(showReply, anim::type::normal);

	_acceptWrap->toggle(state != State::Ready, anim::type::normal);

	if (state == State::Ready) {
		const auto verified = IsVerified(_session, _peer);
		const auto enabled = IsEnabled(_session, _peer);
		if (!verified) {
			_status->setText(u"Сравните отпечаток с собеседником по другому каналу связи. Пока отпечаток не подтверждён, сообщения не шифруются."_q);
		} else {
			_status->setText(enabled
				? tr::lng_owp_e2ee_status_ready(tr::now)
				: u"Сквозное шифрование приостановлено (выключено). Сообщения отправляются обычным текстом."_q);
		}
		_toggle->setText(rpl::single(!verified
			? u"Подтвердить отпечаток"_q
			: enabled
				? u"Отключить шифрование"_q
				: u"Включить шифрование"_q));
		_fingerprintEmoji->setText(
			FingerprintEmoji(_session, _peer));
		_fingerprintText->setText(FingerprintText(_session, _peer));
	}
	_readyWrap->toggle(state == State::Ready, anim::type::normal);
}

void SetupBox::createInvite() {
	_invite = CreateInvite(_session, _peer);
	if (_invite.isEmpty()) {
		Ui::Toast::Show(tr::lng_owp_e2ee_failed(tr::now));
		return;
	}
	refresh();
	_input->setFocusFast();
}

void SetupBox::acceptCode() {
	const auto code = _input->getLastText().trimmed();
	if (code.isEmpty()) {
		return;
	}
	const auto result = AcceptCode(_session, _peer, code);
	if (result.kind == AcceptResult::Kind::Invalid) {
		Ui::Toast::Show(tr::lng_owp_e2ee_bad_code(tr::now));
		return;
	}
	_input->clear();
	_invite.clear();
	refresh();
	if (result.kind == AcceptResult::Kind::ReplyRequired) {
		return;
	}
}

void SetupBox::forget() {
	const auto confirmed = crl::guard(this, [=](Fn<void()> close) {
		Forget(_session, _peer);
		_invite.clear();
		refresh();
		close();
		Ui::Toast::Show(tr::lng_owp_e2ee_forgotten(tr::now));
	});
	getDelegate()->show(Ui::MakeConfirmBox({
		.text = tr::lng_owp_e2ee_forget_confirm(),
		.confirmed = confirmed,
		.confirmText = tr::lng_owp_e2ee_forget(),
	}));
}

} // namespace

void ShowSetupBox(not_null<Main::Session*> session, PeerId peer) {
	Ui::show(Box<SetupBox>(session, peer));
}

QString MenuLabel(not_null<Main::Session*> session, PeerId peer) {
	switch (PeerState(session, peer)) {
	case State::Ready:
		return IsVerified(session, peer)
			? tr::lng_owp_e2ee_menu_ready(tr::now)
			: u"E2EE: подтвердите отпечаток"_q;
	case State::Pending: return tr::lng_owp_e2ee_menu_pending(tr::now);
	case State::None: return tr::lng_owp_e2ee_menu(tr::now);
	}
	return tr::lng_owp_e2ee_menu(tr::now);
}

} // namespace Novagram::E2ee
