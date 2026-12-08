/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <rpl/producer.h>

#include <QtCore/QString>

namespace Data {
enum class StickersType : uchar;
} // namespace Data

class DocumentData;
class HistoryItem;
struct TextWithEntities;

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Confirm {

// Confirmation prompts for sending stickers and GIFs, ported from Nagram.
// Only the outgoing side is touched: nothing is held back once the user
// confirms, and the prompt is skipped entirely while the option is off.

[[nodiscard]] bool AskSticker();
void SetAskSticker(bool value);

[[nodiscard]] bool AskGif();
void SetAskGif(bool value);

// True when the document needs a confirmation before sending. Checks the
// option, so callers do not have to.
[[nodiscard]] bool NeedsStickerConfirm(not_null<DocumentData*> document);
[[nodiscard]] bool NeedsGifConfirm(not_null<DocumentData*> document);

// Shows the prompt and runs `confirmed` only after the user agrees.
// The label names the sticker pack or the GIF, so the box is not a bare
// "are you sure" that the reader cannot act on.
void Ask(
	Window::SessionController *controller,
	not_null<DocumentData*> document,
	bool sticker,
	Fn<void()> confirmed);

// Short description used in the prompt: pack title for stickers, file name
// or "GIF" otherwise.
[[nodiscard]] QString Describe(not_null<DocumentData*> document, bool sticker);

} // namespace Novagram::Confirm
