/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "ui/effects/outline_segments.h"

#include "novagram/novagram_options.h"

#include "ui/arc_angles.h"

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>

namespace Ui {
namespace {

constexpr auto kPi = 3.14159265358979323846;

[[nodiscard]] float64 ClampRadius(
		const QRectF &rect,
		float64 radius) {
	return std::clamp(
		radius,
		0.,
		std::min(rect.width(), rect.height()) / 2.);
}

[[nodiscard]] bool IsCircle(const QRectF &rect, float64 radius) {
	return radius >= std::min(rect.width(), rect.height()) / 2. - 0.01;
}

struct RoundedRectGeometry {
	float64 left = 0.;
	float64 top = 0.;
	float64 right = 0.;
	float64 bottom = 0.;
	float64 radius = 0.;
	float64 width = 0.;
	float64 height = 0.;
	float64 straightWidth = 0.;
	float64 straightHeight = 0.;
	float64 arc = 0.;
	float64 halfEdge = 0.;
	float64 total = 0.;

	RoundedRectGeometry(const QRectF &rect, float64 r)
	: left(rect.left())
	, top(rect.top())
	, right(rect.right())
	, bottom(rect.bottom())
	, radius(r)
	, width(rect.width())
	, height(rect.height())
	, straightWidth(std::max(rect.width() - 2 * r, 0.))
	, straightHeight(std::max(rect.height() - 2 * r, 0.))
	, arc(kPi * r / 2.)
	, halfEdge(std::max(rect.height() / 2. - r, 0.))
	, total(std::max(2. * straightWidth + 2. * straightHeight + 4. * arc, 1e-6)) {
	}
};

[[nodiscard]] QPointF RoundedRectPoint(
		const RoundedRectGeometry &g,
		float64 t) {
	auto progress = t - std::floor(t);
	auto distance = progress * g.total;
	const auto centerY = (g.top + g.bottom) / 2.;

	// Start at right-middle and move counterclockwise.
	if (distance <= g.halfEdge) {
		return { g.right, centerY - distance };
	}
	distance -= g.halfEdge;

	if (g.arc > 0. && distance <= g.arc) {
		const auto angle = (kPi / 2.) * (distance / g.arc);
		return {
			g.right - g.radius + g.radius * std::cos(angle),
			g.top + g.radius - g.radius * std::sin(angle)
		};
	}
	distance -= g.arc;

	if (distance <= g.straightWidth) {
		return { g.right - g.radius - distance, g.top };
	}
	distance -= g.straightWidth;

	if (g.arc > 0. && distance <= g.arc) {
		const auto angle = kPi / 2. + (kPi / 2.) * (distance / g.arc);
		return {
			g.left + g.radius + g.radius * std::cos(angle),
			g.top + g.radius - g.radius * std::sin(angle)
		};
	}
	distance -= g.arc;

	if (distance <= g.straightHeight) {
		return { g.left, g.top + g.radius + distance };
	}
	distance -= g.straightHeight;

	if (g.arc > 0. && distance <= g.arc) {
		const auto angle = kPi + (kPi / 2.) * (distance / g.arc);
		return {
			g.left + g.radius + g.radius * std::cos(angle),
			g.bottom - g.radius - g.radius * std::sin(angle)
		};
	}
	distance -= g.arc;

	if (distance <= g.straightWidth) {
		return { g.left + g.radius + distance, g.bottom };
	}
	distance -= g.straightWidth;

	if (g.arc > 0. && distance <= g.arc) {
		const auto angle = 3. * kPi / 2. + (kPi / 2.) * (distance / g.arc);
		return {
			g.right - g.radius + g.radius * std::cos(angle),
			g.bottom - g.radius - g.radius * std::sin(angle)
		};
	}
	distance -= g.arc;

	if (distance <= g.halfEdge) {
		return { g.right, g.bottom - g.radius - distance };
	}
	return { g.right, centerY };
}

void DrawRoundedSpan(
		QPainter &p,
		const QRectF &rect,
		float64 radius,
		float64 from,
		float64 span,
		const QPen &pen) {
	if (span <= 0. || pen.style() == Qt::NoPen) {
		return;
	}
	const auto g = RoundedRectGeometry(rect, ClampRadius(rect, radius));
	const auto steps = std::clamp(
		int(std::ceil(std::abs(span) * g.total / 1.5)),
		4,
		600);
	auto path = QPainterPath();
	path.moveTo(RoundedRectPoint(g, from));
	for (auto i = 1; i <= steps; ++i) {
		path.lineTo(RoundedRectPoint(
			g,
			from + span * (float64(i) / steps)));
	}
	p.setBrush(Qt::NoBrush);
	p.setPen(pen);
	p.drawPath(path);
}

void PaintEllipseOutlineSegments(
		QPainter &p,
		QRectF ellipse,
		const std::vector<OutlineSegment> &segments,
		float64 fromFullProgress) {
	p.setBrush(Qt::NoBrush);
	const auto size = int(segments.size());
	const auto count = std::min(size, kOutlineSegmentsMax);
	if (count == 1) {
		p.setPen(QPen(segments.front().brush, segments.front().width));
		p.drawEllipse(ellipse);
		return;
	}
	const auto small = 160;
	const auto full = arc::kFullLength;
	const auto separator = (full > 1.1 * small * count)
		? small
		: (full / (count * 1.1));
	const auto left = full - (separator * count);
	const auto length = left / float64(count);
	const auto spin = separator * (1. - fromFullProgress);

	auto start = 0. + (arc::kQuarterLength + (separator / 2)) + (3. * spin);
	auto pen = QPen(
		segments.back().brush,
		segments.back().width,
		Qt::SolidLine,
		Qt::RoundCap);
	p.setPen(pen);
	for (auto i = 0; i != count;) {
		const auto &segment = segments[size - (++i)];
		if (!segment.width) {
			start += length + separator;
			continue;
		} else if (pen.brush() != segment.brush
			|| pen.widthF() != segment.width) {
			pen = QPen(
				segment.brush,
				segment.width,
				Qt::SolidLine,
				Qt::RoundCap);
			p.setPen(pen);
		}
		const auto from = int(base::SafeRound(start));
		const auto till = start + length;
		auto added = spin;
		for (; i != count;) {
			start += length + separator;
			const auto &next = segments[size - (++i)];
			if (next.width) {
				--i;
				break;
			}
			added += (separator + length) * (1. - fromFullProgress);
		}
		p.drawArc(ellipse, from, int(base::SafeRound(till + added)) - from);
	}
}

} // namespace

float64 UserpicOutlineRadius(float64 size) {
	const auto pct = std::clamp(Novagram::OptionAvatarRadius.value(), 0, 100);
	return (size / 2.) * (pct / 100.);
}

void PaintOutlineSegments(
		QPainter &p,
		QRectF ellipse,
		const std::vector<OutlineSegment> &segments,
		float64 fromFullProgress) {
	Expects(!segments.empty());

	PaintEllipseOutlineSegments(
		p,
		std::move(ellipse),
		segments,
		fromFullProgress);
}

void PaintOutlineSegments(
		QPainter &p,
		QRectF rect,
		float64 radius,
		const std::vector<OutlineSegment> &segments,
		float64 fromFullProgress) {
	Expects(!segments.empty());

	const auto r = ClampRadius(rect, radius);
	if (IsCircle(rect, r)) {
		PaintEllipseOutlineSegments(
			p,
			std::move(rect),
			segments,
			fromFullProgress);
		return;
	}
	p.setBrush(Qt::NoBrush);
	const auto size = int(segments.size());
	const auto count = std::min(size, kOutlineSegmentsMax);
	if (count == 1) {
		p.setPen(QPen(segments.front().brush, segments.front().width));
		if (r > 0.01) {
			p.drawRoundedRect(rect, r, r);
		} else {
			p.drawRect(rect);
		}
		return;
	}

	const auto small = 160;
	const auto full = arc::kFullLength;
	const auto separator = (full > 1.1 * small * count)
		? small
		: (full / (count * 1.1));
	const auto left = full - (separator * count);
	const auto length = left / float64(count);
	const auto spin = separator * (1. - fromFullProgress);

	auto start = 0. + (arc::kQuarterLength + (separator / 2)) + (3. * spin);
	auto pen = QPen(
		segments.back().brush,
		segments.back().width,
		Qt::SolidLine,
		Qt::RoundCap);
	for (auto i = 0; i != count;) {
		const auto &segment = segments[size - (++i)];
		if (!segment.width) {
			start += length + separator;
			continue;
		} else if (pen.brush() != segment.brush
			|| pen.widthF() != segment.width) {
			pen = QPen(
				segment.brush,
				segment.width,
				Qt::SolidLine,
				Qt::RoundCap);
		}
		const auto from = start;
		const auto till = start + length;
		auto added = spin;
		for (; i != count;) {
			start += length + separator;
			const auto &next = segments[size - (++i)];
			if (next.width) {
				--i;
				break;
			}
			added += (separator + length) * (1. - fromFullProgress);
		}
		const auto fromT = from / float64(full);
		const auto spanT = (till + added - from) / float64(full);
		DrawRoundedSpan(p, rect, r, fromT, spanT, pen);
	}
}

void PaintOutlineArc(
		QPainter &p,
		const QRectF &rect,
		float64 radius,
		int startAngle,
		int sweepAngle,
		const QPen &pen) {
	if (sweepAngle == 0) {
		return;
	}
	const auto r = ClampRadius(rect, radius);
	if (IsCircle(rect, r)) {
		p.setBrush(Qt::NoBrush);
		p.setPen(pen);
		p.drawArc(rect, startAngle, sweepAngle);
		return;
	}
	const auto full = float64(arc::kFullLength);
	auto from = float64(startAngle) / full;
	auto span = float64(sweepAngle) / full;
	if (span < 0.) {
		from += span;
		span = -span;
	}
	DrawRoundedSpan(p, rect, r, from, span, pen);
}

QLinearGradient UnreadStoryOutlineGradient(
		QRectF rect,
		const QColor &c1,
		const QColor &c2) {
	auto result = QLinearGradient(rect.topRight(), rect.bottomLeft());
	result.setStops({ { 0., c1 }, { 1., c2 } });
	return result;
}

QLinearGradient UnreadStoryOutlineGradient(QRectF rect) {
	return UnreadStoryOutlineGradient(
		std::move(rect),
		st::groupCallLive1->c,
		st::groupCallMuted1->c);
}

} // namespace Ui
