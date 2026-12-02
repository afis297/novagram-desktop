/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QString>
#include <QtCore/QPoint>
#include <rpl/producer.h>
#include "ui/text/text_entity.h"

class QPainter;

namespace Novagram::Privacy {

[[nodiscard]] bool IsScreenshotMode();
void SetScreenshotMode(bool enabled);
void ToggleScreenshotMode();
[[nodiscard]] rpl::producer<bool> ScreenshotModeValue();

[[nodiscard]] QString MaskedName(uint64 peerBareId, bool isUser, bool isChannel);
[[nodiscard]] QString MaskedUsername(uint64 peerBareId);

void PaintMaskedUserpic(
	QPainter &p,
	uint64 peerBareId,
	QPoint pos,
	int size,
	bool circle);

[[nodiscard]] TextWithEntities MaskText(const TextWithEntities &original);

} // namespace Novagram::Privacy
