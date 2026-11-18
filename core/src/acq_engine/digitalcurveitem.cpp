/*
 * Copyright (c) 2024 Analog Devices Inc.
 *
 * This file is part of Scopy
 * (see https://www.github.com/analogdevicesinc/scopy).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include <core/acq_engine/digitalcurveitem.h>

#include <gui/annotationcurve.h>
#include <gui/plotaxis.h>
#include <gui/plotaxishandle.h>
#include <gui/style.h>
#include <gui/style_attributes.h>

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QPen>

#include <QwtScaleMap>
#include <QwtText>

#include <algorithm>
#include <cmath>

namespace scopy {
namespace acq {

namespace {
// Match AnnotationCurve's kMaxRowHeightPx (gui/src/annotationcurve.cpp:52)
// so digital rows and annotation rows stack visually at the same pitch.
constexpr double kRowHeightPx = 24.0;
constexpr double kBaselinePadPx = 3.0; // inset so 0/1 lines don't touch band edges
constexpr double kSampleDotMinPx = 4.0;
constexpr double kSampleDotRadiusPx = 2.0;
} // namespace

DigitalCurveItem::DigitalCurveItem(const QString &title, PlotAxis *xAxis, PlotAxis *yAxis, PlotAxisHandle *handle)
	: QwtPlotItem(QwtText(title))
	, m_xAxis(xAxis)
	, m_yAxis(yAxis)
	, m_handle(handle)
	, m_title(title)
	, m_color(0x4a, 0xb8, 0xff)
	, m_heightPx(kRowHeightPx)
{
	setItemAttribute(QwtPlotItem::AutoScale, false);
	setItemAttribute(QwtPlotItem::Legend, false);
	setRenderHint(QwtPlotItem::RenderAntialiased, false);

	if(m_xAxis && m_yAxis)
		setAxes(m_xAxis->axisId(), m_yAxis->axisId());

	setZ(20.0);
}

DigitalCurveItem::~DigitalCurveItem() = default;

void DigitalCurveItem::setSamples(const QVector<quint8> &samples)
{
	m_samples = samples;
	itemChanged();
}

void DigitalCurveItem::clear()
{
	m_samples.clear();
	itemChanged();
}

void DigitalCurveItem::setSampleCount(quint64 n)
{
	if(m_sampleCount == n)
		return;
	m_sampleCount = n;
	itemChanged();
}

void DigitalCurveItem::setXTransform(double offset, double scale)
{
	if(m_xOffset == offset && m_xScale == scale)
		return;
	m_xOffset = offset;
	m_xScale = scale;
	itemChanged();
}

void DigitalCurveItem::setName(const QString &name)
{
	if(m_title == name)
		return;
	m_title = name;
	setTitle(name);
	itemChanged();
}

void DigitalCurveItem::setColor(const QColor &c)
{
	if(m_color == c)
		return;
	m_color = c;
	itemChanged();
}

void DigitalCurveItem::setHeight(double px)
{
	if(m_heightPx == px)
		return;
	m_heightPx = px;
	itemChanged();
}

void DigitalCurveItem::setShowSamples(bool on)
{
	if(m_showSamples == on)
		return;
	m_showSamples = on;
	itemChanged();
}

void DigitalCurveItem::draw(QPainter *painter, const QwtScaleMap &xMap, const QwtScaleMap &yMap,
			    const QRectF &canvasRect) const
{
	if(!m_handle)
		return;

	const double bandTopScale = m_handle->getPosition();
	const double bandTopPx = yMap.transform(bandTopScale);
	const double bandBottomPx = bandTopPx + m_heightPx;

	painter->save();
	painter->setClipRect(canvasRect);
	painter->setFont(QApplication::font());

	// Label geometry (computed here but drawn LAST so the waveform stays
	// underneath, matching AnnotationCurve which draws its row label on
	// top of the annotations). Label is anchored to the LEFT edge of the
	// canvas, its text past the handle, with a right-pointing ">" chevron.
	const QFontMetrics fm = painter->fontMetrics();
	const double labelH = std::min(m_heightPx, kRowHeightPx);
	const double topPx = bandTopPx + (m_heightPx - labelH) / 2.0;
	const double bottomPx = topPx + labelH;

	// The 0-level sits near the bottom of the band, the 1-level near the
	// top, with a small pixel inset so lines don't overlap adjacent rows.
	const double yHi = bandTopPx + kBaselinePadPx;
	const double yLo = bandBottomPx - kBaselinePadPx;

	const int nSamples = m_samples.size();
	const quint64 total = m_sampleCount > 0 ? m_sampleCount : static_cast<quint64>(nSamples);

	// --- Waveform (drawn first, behind label) --------------------------
	if(!m_samples.isEmpty() && total > 0 && nSamples > 0) {
		painter->setPen(QPen(m_color, 1.4));

		// Map sample index -> canvas x pixel. Samples occupy the full
		// x-axis scale range [0..total-1], proportional layout across
		// current view. No left-clamp — the label is drawn on top.
		auto sampleToPx = [&](double sampleIndex) {
			return xMap.transform(m_xOffset + sampleIndex * m_xScale);
		};

		const double sampleStride = static_cast<double>(total) / static_cast<double>(nSamples);

		QVector<QPointF> pts;
		pts.reserve(nSamples * 2 + 2);

		double level = (m_samples[0] ? yHi : yLo);
		pts.append(QPointF(sampleToPx(0.0), level));

		for(int i = 1; i < nSamples; ++i) {
			const double y = (m_samples[i] ? yHi : yLo);
			if(y == level) {
				continue;
			}
			level = y;
			const double x = sampleToPx(i * sampleStride);
			if(x - pts.last().x() < 1.0) {
				continue;
			}
			const double before = (y == yHi ? yLo : yHi);
			if(pts.last().y() != before) {
				pts.append(QPointF(pts.last().x(), before));
			}
			pts.append(QPointF(x, before));
			pts.append(QPointF(x, y));
		}
		// Trailing horizontal to the right edge of the wave area.
		const double xEnd = sampleToPx((nSamples - 1) * sampleStride);
		if(pts.last().y() != level) {
			pts.append(QPointF(pts.last().x(), level));
		}
		pts.append(QPointF(xEnd, level));

		painter->drawPolyline(pts.constData(), pts.size());

		const double pitch = std::abs(sampleToPx(sampleStride) - sampleToPx(0.0));
		if(m_showSamples && pitch >= kSampleDotMinPx) {
			const double a = (xMap.invTransform(canvasRect.left()) - m_xOffset) / (m_xScale * sampleStride);
			const double b =
				(xMap.invTransform(canvasRect.right()) - m_xOffset) / (m_xScale * sampleStride);
			const int first = std::clamp(static_cast<int>(std::floor(std::min(a, b))), 0, nSamples - 1);
			const int last = std::clamp(static_cast<int>(std::ceil(std::max(a, b))), 0, nSamples - 1);
			painter->setRenderHint(QPainter::Antialiasing, true);
			painter->setPen(Qt::NoPen);
			painter->setBrush(m_color);
			for(int i = first; i <= last; ++i) {
				const QPointF c(sampleToPx(i * sampleStride), m_samples[i] ? yHi : yLo);
				painter->drawEllipse(c, kSampleDotRadiusPx, kSampleDotRadiusPx);
			}
			painter->setRenderHint(QPainter::Antialiasing, false);
		}
	}

	// --- Row label (drawn on top of waveform) --------------------------
	AnnotationCurve::drawRowLabel(painter, canvasRect.left(), topPx, bottomPx, fm.horizontalAdvance(m_title),
				      AnnotationCurve::HANDLE_CLEAR_PX, m_color, m_title);

	painter->restore();
}

} // namespace acq
} // namespace scopy
