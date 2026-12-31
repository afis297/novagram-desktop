/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_confirm.h"

#include "novagram/novagram_options.h"

#include "chat_helpers/stickers_lottie.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_session.h"
#include "data/stickers/data_stickers.h"
#include "data/stickers/data_stickers_set.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "boxes/abstract_box.h"
#include "ui/boxes/confirm_box.h"
#include "ui/image/image.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "window/window_session_controller.h"

namespace Novagram::Confirm {
namespace {

[[nodiscard]] object_ptr<Ui::RpWidget> MakePreview(
		not_null<DocumentData*> document,
		bool sticker) {
	// A bare nullptr selects object_ptr(std::nullptr_t), which leaves _object empty
	// and makes raw null; pass a typed null QWidget* to construct the actual widget.
	auto result = object_ptr<Ui::RpWidget>(static_cast<QWidget*>(nullptr));
	const auto raw = result.data();
	raw->setFixedSize(150, 150);

	const auto media = document->createMediaView();
	const auto origin = sticker
		? document->stickerSetOrigin()
		: Data::FileOrigin();
	if (sticker) {
		media->thumbnailWanted(origin);
		media->checkStickerSmall();
	} else {
		media->thumbnailWanted(origin);
	}
	document->session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		raw->update();
	}, raw->lifetime());

	raw->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(raw);
		auto hq = PainterHighQualityEnabler(p);
		const auto rect = QRect(QPoint(), raw->size());
		const auto drawImage = [&](const QImage &image) {
			if (image.isNull()) {
				return false;
			}
			const auto scaled = image.size().scaled(
				rect.size(),
				Qt::KeepAspectRatio);
			auto target = QRect(QPoint(), scaled);
			target.moveCenter(rect.center());
			p.drawImage(target, image);
			return true;
		};
		if (sticker) {
			if (const auto image = media->getStickerSmall()) {
				if (drawImage(image->original())) {
					return;
				}
			}
			ChatHelpers::PaintStickerThumbnailPath(p, media.get(), rect);
		} else if (const auto image = media->thumbnail()) {
			drawImage(image->original());
		}
	}, raw->lifetime());

	return result;
}

[[nodiscard]] bool IsRussian() {
	// Confirmation boxes are built per send, not per frame, so a plain check
	// is enough here and no caching is needed.
	return Lang::Instance().id().startsWith(u"ru"_q);
}

} // namespace

bool AskSticker() {
	return OptionConfirmSticker.value();
}

void SetAskSticker(bool value) {
	OptionConfirmSticker.set(value);
}

bool AskGif() {
	return OptionConfirmGif.value();
}

void SetAskGif(bool value) {
	OptionConfirmGif.set(value);
}

QString Describe(not_null<DocumentData*> document, bool sticker) {
	if (sticker) {
		if (const auto info = document->sticker()) {
			const auto &sets = document->owner().stickers().sets();
			if (const auto i = sets.find(info->set.id); i != sets.end()) {
				if (const auto set = i->second.get()) {
					if (!set->title.isEmpty()) {
						return set->title;
					}
				}
			}
		}
		return IsRussian() ? u"стикер"_q : u"sticker"_q;
	}
	const auto &name = document->filename();
	if (!name.isEmpty()) {
		return name;
	}
	return u"GIF"_q;
}

bool NeedsStickerConfirm(not_null<DocumentData*> document) {
	// Emoji are typed into the text, not sent as a message, so a prompt for
	// them would break typing.
	const auto info = document->sticker();
	if (!info || info->setType == Data::StickersType::Emoji) {
		return false;
	}
	return AskSticker();
}

bool NeedsGifConfirm(not_null<DocumentData*> document) {
	return AskGif();
}

void Ask(
		Window::SessionController *controller,
		not_null<DocumentData*> document,
		bool sticker,
		Fn<void()> confirmed) {
	const auto isRu = IsRussian();
	const auto what = Describe(document, sticker);
	auto text = sticker
		? (isRu ? u"Отправить стикер: %1?"_q.arg(what) : u"Send sticker: %1?"_q.arg(what))
		: (isRu ? u"Отправить GIF: %1?"_q.arg(what) : u"Send GIF: %1?"_q.arg(what));
	auto send = sticker
		? (isRu ? u"Отправить"_q : u"Send"_q)
		: (isRu ? u"Отправить"_q : u"Send"_q);

	auto box = Ui::MakeConfirmBox({
		.text = text,
		.confirmed = [cb = std::move(confirmed)](Fn<void()> close) {
			close();
			if (cb) {
				cb();
			}
		},
		.confirmText = send,
		.preview = MakePreview(document, sticker),
	});

	if (controller) {
		controller->uiShow()->showBox(std::move(box));
	} else {
		Ui::show(std::move(box));
	}
}

} // namespace Novagram::Confirm
