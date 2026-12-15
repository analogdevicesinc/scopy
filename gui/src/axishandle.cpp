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

#include "axishandle.h"
#include "qcoreevent.h"
#include "qpainter.h"
#include <qwt_scale_div.h>
#include <QIcon>
#include <QMouseEvent>
#include <QPainterPath>
#include <algorithm>
#include <style.h>

using namespace scopy;

static QString elidedName(const QFontMetrics &fm, const QString &name)
{
	return fm.elidedText(name, Qt::ElideRight, fm.horizontalAdvance(QLatin1Char('M')) * 6);
}

static QColor mix(const QColor &a, const QColor &b, qreal t)
{
	return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
				a.blueF() * (1 - t) + b.blueF() * t);
}

static QColor solidFill(const QColor &color)
{
	const QColor toward = Style::getColor(json::theme::content_default);
	const QColor text = Style::getColor(json::theme::background_plot);
	QColor fill = color;
	for(qreal t = 0.1; t <= 1.0 && Style::getContrastRatio(fill, text) < 4.5; t += 0.1) {
		fill = mix(color, toward, t);
	}
	return fill;
}

AxisHandle::AxisHandle(QwtAxisId axisId, HandlePos handlePos, QwtPlot *plot)
	: QWidget(plot->canvas())
	, m_axisId(axisId)
	, m_plot(plot)
	, m_color(Style::getColor(json::theme::content_silent))
	, m_handlePos(handlePos)
	, m_pos(QPoint(0, 0))
	, m_handleSize(17)
	, m_isHovering(false)
	, m_pressed(false)
	, m_bounded(true)
	, m_grabOffset(0)
	, m_barVisibility(BarVisibility::ALWAYS)
{
	init();
}

AxisHandle::~AxisHandle() {}

uint AxisHandle::getLineWidth() { return m_pen.width(); }

void AxisHandle::setLineWidth(int width) { m_pen.setWidth(width); }

QColor AxisHandle::getColor() { return m_color; }

void AxisHandle::setName(const QString &name)
{
	m_name = name;
	update();
}

QString AxisHandle::getName() const { return m_name; }

QwtAxisId AxisHandle::getAxisId() { return m_axisId; }

int AxisHandle::getPos() { return m_axisId.isXAxis() ? m_pos.x() : m_pos.y(); }

void AxisHandle::setPosSilent(int pos)
{
	m_axisId.isXAxis() ? m_pos.setX(pos) : m_pos.setY(pos);
	// Before update(): the repaint is clipped to the mask, and a handle that jumped would
	// otherwise only be redrawn where it was.
	updateMask();
	update();
}

bool AxisHandle::barShown() const
{
	return m_barVisibility == BarVisibility::ALWAYS || (m_barVisibility == BarVisibility::ON_HOVER && m_isHovering);
}

void AxisHandle::updateMask()
{
	QRegion region(getTabRect(true));
	if(barShown()) {
		region += QRegion(getRectFromLine(getLine()));
	}
	setMask(region);
}

void AxisHandle::setBarVisibility(BarVisibility bar) { m_barVisibility = bar; }

BarVisibility AxisHandle::getBarVisibility() { return m_barVisibility; }

HandlePos AxisHandle::getHandlePos() { return m_handlePos; }

void AxisHandle::setBounded(bool bounded) { m_bounded = bounded; }

bool AxisHandle::isBounded() const { return m_bounded; }

void AxisHandle::setAxis(QwtAxisId axis)
{
	m_axisId = axis;
	update();
}

void AxisHandle::setHandlePos(HandlePos pos)
{
	m_handlePos = pos;
	updateHandleOrientation();
}

void AxisHandle::setHandle(HandleOrientation orientation)
{
	m_handle = QIcon(":/gui/icons/handle_arrow.svg").pixmap(m_handleSize * 4, m_handleSize * 4);
	m_handle.setDevicePixelRatio(1);

	if(m_handlePos == HandlePos::NORTH_OR_WEST)
		m_handle = m_handle.transformed(QTransform().scale(-1, -1));

	if(m_axisId.isYAxis())
		m_handle = m_handle.transformed(QTransform().rotate(-90));

	if(orientation != HandleOrientation::TO_CENTER) {
		if(orientation == HandleOrientation::TO_MIN) {
			m_handle = m_handle.transformed(QTransform().rotate(-90));
		}
		if(orientation == HandleOrientation::TO_MAX) {
			m_handle = m_handle.transformed(QTransform().rotate(90));
		}

		if(m_axisId.isYAxis()) {
			m_handle = m_handle.transformed(QTransform().rotate(180));
		}

		if(m_handlePos == HandlePos::NORTH_OR_WEST) {
			m_handle = m_handle.transformed(QTransform().rotate(180));
		}
	}
}

void AxisHandle::init()
{
	installEventFilter(this);
	m_plot->canvas()->installEventFilter(this);
	setAttribute(Qt::WA_TransparentForMouseEvents, false);

	m_pen = QPen(m_color, 1, Qt::DashLine);
	setHandle();
}

void AxisHandle::setColor(const QColor &color)
{
	m_color = color;
	m_pen.setColor(color);
	update();
}

void AxisHandle::setPos(int pos)
{
	setPosSilent(pos);
	Q_EMIT pixelPosChanged(pos);
}

QRect AxisHandle::getTabRect(bool enlarged)
{
	const QFontMetrics fm(font());
	const int pad = Style::getDimension(json::global::radius_1);
	const int grow = enlarged ? pad * 2 : 0;
	const int h = fm.height() + (m_name.isEmpty() ? 2 : pad * 2) + grow;
	const int w =
		(m_name.isEmpty() ? fm.height() + 2 : fm.horizontalAdvance(elidedName(fm, m_name)) + pad * 3) + grow;
	const bool nearEdge = m_handlePos == HandlePos::NORTH_OR_WEST;

	if(m_axisId.isXAxis()) {
		const int x = std::clamp(m_pos.x() - w / 2, 0, std::max(0, width() - w));
		return QRect(x, nearEdge ? 0 : height() - h, w, h);
	}
	const int y = std::clamp(m_pos.y() - h / 2, 0, std::max(0, height() - h));
	return QRect(nearEdge ? 0 : width() - w, y, w, h);
}

QLine AxisHandle::getLine()
{
	QLine line;
	if(m_axisId.isXAxis()) {
		line = QLine(m_pos.x(), height(), m_pos.x(), 0);
	} else {
		line = QLine(width(), m_pos.y(), 0, m_pos.y());
	}
	return line;
}

QRect AxisHandle::getRectFromLine(QLine line)
{
	QRect rect;
	if(m_axisId.isXAxis()) {
		rect = QRect(QPoint(line.x1() - m_pen.width(), line.y2()),
			     QPoint(line.x2() + m_pen.width(), line.y1()));
	} else {
		rect = QRect(QPoint(line.x2(), line.y1() - m_pen.width()),
			     QPoint(line.x1(), line.y2() + m_pen.width()));
	}
	return rect;
}

void AxisHandle::updateHandleOrientation()
{
	const QRect tab = getTabRect(true);
	if(m_axisId.isXAxis()) {
		if(tab.x() == 0) {
			setHandle(HandleOrientation::TO_MIN);
		} else if(tab.x() == width() - tab.width()) {
			setHandle(HandleOrientation::TO_MAX);
		} else {
			setHandle(HandleOrientation::TO_CENTER);
		}
	} else {
		if(tab.y() == 0) {
			setHandle(HandleOrientation::TO_MIN);
		} else if(tab.y() == height() - tab.height()) {
			setHandle(HandleOrientation::TO_MAX);
		} else {
			setHandle(HandleOrientation::TO_CENTER);
		}
	}
}

void AxisHandle::paintEvent(QPaintEvent *event)
{
	QPainter p(this);
	p.setBrush(m_color);
	p.setPen(m_pen);
	p.setRenderHint(QPainter::Antialiasing);

	if(barShown()) {
		if(m_pressed) {
			QPen solid(m_pen);
			solid.setStyle(Qt::SolidLine);
			p.setPen(solid);
		}
		p.drawLine(getLine());
	}
	updateMask();

	paintTab(p);
}

void AxisHandle::paintTab(QPainter &p)
{
	const QRectF rect = QRectF(getTabRect(m_isHovering)).adjusted(0.5, 0.5, -0.5, -0.5);
	const qreal radius = Style::getDimension(json::global::radius_1);

	QRectF edge = rect;
	if(m_axisId.isXAxis()) {
		m_handlePos == HandlePos::NORTH_OR_WEST ? edge.setBottom(rect.center().y())
							: edge.setTop(rect.center().y());
	} else {
		m_handlePos == HandlePos::NORTH_OR_WEST ? edge.setRight(rect.center().x())
							: edge.setLeft(rect.center().x());
	}
	QPainterPath shape;
	shape.setFillRule(Qt::WindingFill);
	shape.addRoundedRect(rect, radius, radius);
	shape.addRect(edge);
	shape = shape.simplified();

	const QColor bg = Style::getColor(json::theme::background_plot);
	QColor fill;
	QColor text = bg;
	if(m_pressed) {
		fill = solidFill(QColor::fromHsvF(m_color.hsvHueF(), std::min(1.0, m_color.hsvSaturationF() * 1.3),
						  m_color.valueF()));
	} else if(m_isHovering) {
		fill = solidFill(m_color);
	} else {
		fill = mix(bg, m_color, 0.2);
		text = Style::getContrastRatio(m_color, bg) >= 4.5 ? m_color
								   : Style::getColor(json::theme::content_default);
	}

	p.setPen(m_isHovering ? Qt::NoPen : QPen(m_color, 1));
	p.setBrush(fill);
	p.drawPath(shape);

	if(!m_name.isEmpty()) {
		p.setPen(text);
		p.drawText(rect, Qt::AlignCenter, elidedName(QFontMetrics(font()), m_name));
		return;
	}

	updateHandleOrientation();
	QPixmap arrow(m_handle.size());
	arrow.fill(Qt::transparent);
	QPainter ap(&arrow);
	ap.drawPixmap(0, 0, m_handle);
	ap.setCompositionMode(QPainter::CompositionMode_SourceIn);
	ap.fillRect(arrow.rect(), text);
	ap.end();
	const qreal side = rect.height() * 1.2;
	QRectF target(0, 0, side, side);
	target.moveCenter(rect.center());
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawPixmap(target, arrow, arrow.rect());
}

void AxisHandle::onMouseMove(QPointF pos)
{
	if(m_axisId.isXAxis()) {
		const double x = pos.x() + m_grabOffset;
		if(m_bounded) {
			setPos(std::min(m_plot->canvas()->width() - 1., std::max(x, 0.)));
		} else {
			setPos(x);
		}
	} else {
		const double y = pos.y() + m_grabOffset;
		if(m_bounded) {
			setPos(std::min(m_plot->canvas()->height() - 1., std::max(y, 0.)));
		} else {
			setPos(y);
		}
	}
}

bool AxisHandle::onMouseButtonPress(QPointF pos)
{
	if(getTabRect(true).contains(pos.toPoint())) {
		m_isHovering = true;
		m_pressed = true;
		const int at = m_axisId.isXAxis() ? pos.x() : pos.y();
		const int extent = m_axisId.isXAxis() ? width() : height();
		// A handle pinned to the edge from off the canvas jumps to the cursor, so one drag brings it back.
		const bool offCanvas = getPos() < 0 || getPos() >= extent;
		m_grabOffset = offCanvas ? 0 : getPos() - at;
		if(offCanvas) {
			setPos(at);
		}
		setCursor(Qt::ClosedHandCursor);
		update();
		return true;
	}
	return false;
}

void AxisHandle::onMouseButtonRelease()
{
	if(m_isHovering) {
		m_pressed = false;
		update();
	}
	setCursor(Qt::OpenHandCursor);
}

bool AxisHandle::onEnter(QPointF pos)
{
	if(getTabRect(true).contains(pos.toPoint())) {
		m_isHovering = true;
		updateMask();
		update();
		setCursor(Qt::OpenHandCursor);
		return true;
	}
	return false;
}

void AxisHandle::onLeave()
{
	m_isHovering = false;
	updateMask();
	update();
	setCursor(Qt::ArrowCursor);
}

void AxisHandle::onResize() { setFixedSize(QSize(m_plot->canvas()->size())); }

void AxisHandle::onDoubleClick(QPointF pos)
{
	if(getTabRect(true).contains(pos.toPoint())) {
		if(m_axisId.isXAxis()) {
			setPos(m_plot->canvas()->width() / 2);
		} else {
			setPos(m_plot->canvas()->height() / 2);
		}
	}
}

bool AxisHandle::eventFilter(QObject *object, QEvent *event)
{
	if(event->type() == QEvent::MouseButtonRelease) {
		onMouseButtonRelease();

	} else if(event->type() == QEvent::Leave) {
		onLeave();

	} else if(event->type() == QEvent::MouseButtonDblClick) {
		onDoubleClick(dynamic_cast<QMouseEvent *>(event)->pos());

	} else if(event->type() == QEvent::Resize) {
		onResize();

	} else if(event->type() == QEvent::Enter) {
		if(onEnter(dynamic_cast<QEnterEvent *>(event)->pos())) {
			return true;
		}
	} else if(event->type() == QEvent::MouseButtonPress) {
		if(onMouseButtonPress(dynamic_cast<QMouseEvent *>(event)->pos())) {
			return true;
		}
	}
	if(event->type() == QEvent::MouseMove && m_pressed) {
		onMouseMove(dynamic_cast<QMouseEvent *>(event)->pos());
		return true;
	}

	return QObject::eventFilter(object, event);
}

#include "moc_axishandle.cpp"
