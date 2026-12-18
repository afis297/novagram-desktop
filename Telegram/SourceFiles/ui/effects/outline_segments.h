/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QRectF>
#include <QtGui/QBrush>
#include <QtGui/QLinearGradient>
#include <QtGui/QPen>

#include <vector>

class QPainter;

namespace Ui {

inline constexpr auto kOutlineSegmentsMax = 50;

struct OutlineSegment {
	QBrush brush;
	float64 width = 0.;
};

[[nodiscard]] float64 UserpicOutlineRadius(float64 size);

void PaintOutlineSegments(
	QPainter &p,
	QRectF ellipse,
	const std::vector<OutlineSegment> &segments,
	float64 fromFullProgress = 1.);

void PaintOutlineSegments(
	QPainter &p,
	QRectF rect,
	float64 radius,
	const std::vector<OutlineSegment> &segments,
	float64 fromFullProgress = 1.);

void PaintOutlineArc(
	QPainter &p,
	const QRectF &rect,
	float64 radius,
	int startAngle,
	int sweepAngle,
	const QPen &pen);

[[nodiscard]] QLinearGradient UnreadStoryOutlineGradient(
	QRectF rect,
	const QColor &c1,
	const QColor &c2);
[[nodiscard]] QLinearGradient UnreadStoryOutlineGradient(QRectF rect = {});

} // namespace Ui
