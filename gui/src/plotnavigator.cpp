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

#include "plotnavigator.hpp"
#include "plotmagnifier.hpp"
#include "plotzoomer.hpp"
#include "qevent.h"

#include <QPushButton>
#include <hoverwidget.h>
#include <plotaxis.h>
#include <stylehelper.h>

using namespace scopy;

Navigator::Navigator()
{
	history = new QStack<QRectF>();
	lastOperation = navigationType::None;
}

Navigator::~Navigator()
{
	delete history;
	if(magnifier)
		magnifier->deleteLater();
	if(zoomer)
		zoomer->deleteLater();
}

PlotNavigator::PlotNavigator(PlotWidget *plotWidget, QSet<PlotChannel *> *channels)
	: QObject(plotWidget->plot())
	, m_plotWidget(plotWidget)
	, m_plot(plotWidget->plot())
	, m_axes(new QSet<QwtAxisId>())
	, m_channels(channels)
	, m_navigators(new QSet<Navigator *>())
	, m_en(true)
	, m_historyEn(true)
	, m_autoBase(true)
	, m_zoomerEn(true)
	, m_magnifierEn(true)
	, m_resetOnNewBase(true)
	, m_zoomerXModifier(Qt::ShiftModifier)
	, m_zoomerYModifier(Qt::ControlModifier)
	, m_zoomerXYModifier(Qt::NoModifier)
	, m_magnifierPanModifier(Qt::ShiftModifier)
	, m_magnifierZoomModifier(Qt::NoModifier)
	, m_resetButton(nullptr)
{
	init();
}

PlotNavigator::PlotNavigator(QwtPlot *plot, QSet<QwtAxisId> *axes, QObject *parent)
	: QObject(parent ? parent : plot)
	, m_plotWidget(nullptr)
	, m_plot(plot)
	, m_axes(axes)
	, m_channels(new QSet<PlotChannel *>())
	, m_navigators(new QSet<Navigator *>())
	, m_en(true)
	, m_historyEn(true)
	, m_autoBase(true)
	, m_zoomerEn(true)
	, m_magnifierEn(true)
	, m_resetOnNewBase(true)
	, m_zoomerXModifier(Qt::ShiftModifier)
	, m_zoomerYModifier(Qt::ControlModifier)
	, m_zoomerXYModifier(Qt::NoModifier)
	, m_magnifierPanModifier(Qt::ShiftModifier)
	, m_magnifierZoomModifier(Qt::NoModifier)
	, m_resetButton(nullptr)
{
	initResetButton();
	setResetButtonEn(true);
	initNavigators();
	connect(this, &PlotNavigator::undo, this, &PlotNavigator::onUndo);
	connect(this, &PlotNavigator::reset, this, &PlotNavigator::onReset);
	setEnabled(m_en);
	setHistoryEn(m_historyEn);
}

void PlotNavigator::init()
{
	for(PlotChannel *ch : *m_channels) {
		m_axes->insert(ch->xAxis()->axisId());
		m_axes->insert(ch->yAxis()->axisId());
	}

	initResetButton();
	setResetButtonEn(true);

	initNavigators();
	connect(this, &PlotNavigator::undo, this, &PlotNavigator::onUndo);
	connect(this, &PlotNavigator::reset, this, &PlotNavigator::onReset);

	setEnabled(m_en);
	setHistoryEn(m_historyEn);
}

void PlotNavigator::initNavigators()
{
	// this zoomer is only used for drawing the zoom selection rectangle
	m_visibleZoomer = new PlotZoomer(m_plot);
	m_visibleZoomer->setBlockZoomEn(true);
	m_visibleZoomer->setBlockZoomResetEn(true);
	m_visibleZoomer->setEnabled(false);
	m_visibleZoomer->setMinimumZoom(0);

	for(QwtAxisId axisId : *m_axes) {
		addNavigators(axisId);
	}
}

void PlotNavigator::initResetButton()
{
	m_resetButton = new QPushButton(m_plot->canvas());
	QIcon icon(QPixmap(":/gui/icons/search_crossed.svg"));
	m_resetButton->setFlat(true);
	m_resetButton->setIcon(icon);
	m_resetButton->hide();

	connect(m_resetButton, &QPushButton::clicked, this, [this]() { Q_EMIT reset(); });
	connect(this, &PlotNavigator::rectChanged, this, [this]() { m_resetButton->setVisible(isZoomed()); });

	m_resetHover = new HoverWidget(m_resetButton, m_plot->canvas(), m_plot->canvas());
	m_resetHover->setAnchorPos(HoverPosition::HP_BOTTOMRIGHT);
	m_resetHover->setContentPos(HoverPosition::HP_TOPLEFT);
	m_resetHover->setAnchorOffset(QPoint(-6, -6));
	m_resetHover->show();
}

QWidget *PlotNavigator::canvas() { return m_plot->canvas(); }

bool PlotNavigator::eventFilter(QObject *object, QEvent *event)
{
	if(event->type() == QEvent::MouseButtonRelease) {
		QMouseEvent *mouseEvent = dynamic_cast<QMouseEvent *>(event);

		if(mouseEvent->button() == Qt::MouseButton::RightButton) {
			if(m_historyEn) {
				Q_EMIT undo();
			} else {
				Q_EMIT reset();
			}
		}
	} else if(event->type() == QEvent::KeyPress) {
		QKeyEvent *keyEvent = dynamic_cast<QKeyEvent *>(event);

		if(keyEvent->modifiers().testFlag(m_zoomerXModifier)) {
			setZoomerXAxesEn(true);
			setZoomerYAxesEn(false);
		} else if(keyEvent->modifiers().testFlag(m_zoomerYModifier)) {
			setZoomerXAxesEn(false);
			setZoomerYAxesEn(true);
		} else if(keyEvent->modifiers().testFlag(m_zoomerXYModifier)) {
			setZoomerXAxesEn(true);
			setZoomerYAxesEn(true);
		}
	} else if(event->type() == QEvent::KeyRelease) {
		QKeyEvent *keyEvent = dynamic_cast<QKeyEvent *>(event);

		if(m_zoomerXYModifier ==
		   Qt::NoModifier) { // we can't catch NoModifier event so it assumes it's always enabled
			setZoomerXAxesEn(true);
			setZoomerYAxesEn(true);
		} else {
			if(keyEvent->modifiers().testFlag(m_zoomerXModifier) ||
			   keyEvent->modifiers().testFlag(m_zoomerYModifier) ||
			   keyEvent->modifiers().testFlag(m_zoomerXYModifier)) {
				setZoomerXAxesEn(false);
				setZoomerYAxesEn(false);
			}
		}
	}

	return QObject::eventFilter(object, event);
}

QSet<Navigator *> *PlotNavigator::navigators() { return m_navigators; }

void PlotNavigator::addRectToHistory(Navigator *nav, const QRectF &rect, navigationType type)
{
	if(m_historyEn) {
		if(nav->lastOperation == type && (type == navigationType::Magnify || type == navigationType::Pan)) {
			nav->history->pop();
		}
		nav->history->push(rect);
		nav->lastOperation = type;
	}
}

void PlotNavigator::addNavigators(QwtAxisId axisId)
{
	Navigator *nav = new Navigator();
	PlotMagnifier *magnifier = createMagnifier(axisId);
	PlotZoomer *zoomer = createZoomer(axisId);

	nav->magnifier = magnifier;
	nav->zoomer = zoomer;
	m_navigators->insert(nav);

	connect(magnifier, &PlotMagnifier::zoomedRect, this, [this, nav](const QRectF &rect) {
		addRectToHistory(nav, rect, navigationType::Magnify);
		Q_EMIT rectChanged(rect, navigationType::Magnify);
	});
	connect(magnifier, &PlotMagnifier::pannedRect, this, [this, nav](const QRectF &rect) {
		addRectToHistory(nav, rect, navigationType::Pan);
		Q_EMIT rectChanged(rect, navigationType::Pan);
	});
	connect(zoomer, &PlotZoomer::zoomed, this, [this, nav](const QRectF &rect) {
		addRectToHistory(nav, rect, navigationType::Zoom);
		Q_EMIT rectChanged(rect, navigationType::Zoom);
	});

	connect(magnifier, &PlotMagnifier::reset, this,
		[this, zoomer]() { Q_EMIT rectChanged(zoomer->zoomBase(), navigationType::None); });
	connect(zoomer, &PlotZoomer::reset, this,
		[this, zoomer]() { Q_EMIT rectChanged(zoomer->zoomBase(), navigationType::None); });

	PlotAxis *plotAxis = m_plotWidget ? m_plotWidget->plotAxisFromId(axisId) : nullptr;
	if(plotAxis) {
		connect(plotAxis, &PlotAxis::axisScaleUpdated, this, [=]() { onAxisScaleUpdated(axisId); });
	}

	Q_EMIT addedNavigator(nav);
}

// Each navigator is built for one axis, yet still holds the default for the other
// (XBottom/YLeft), so matching on both ids would also catch the navigator of another axis
static bool ownsAxis(Navigator *nav, QwtAxisId axisId)
{
	return (nav->magnifier->isXAxisEn() && nav->magnifier->getXAxis() == axisId) ||
		(nav->magnifier->isYAxisEn() && nav->magnifier->getYAxis() == axisId);
}

static bool navZoomed(Navigator *nav)
{
	return (nav->zoomer->isEnabled() && nav->zoomer->isZoomed()) ||
		(nav->magnifier->isEnabled() && nav->magnifier->isZoomed()) &&
		nav->zoomer->getCurrentRect() != nav->zoomer->zoomBase();
}

// Only this axis's own zoom is affected: a waterfall's time axis moving every row must not
// reset its frequency zoom, nor rebase it to the zoomed view
void PlotNavigator::onAxisScaleUpdated(QwtAxisId axisId)
{
	if(!m_autoBase) {
		return;
	}
	bool zoomed = false;
	for(Navigator *nav : *m_navigators) {
		if(ownsAxis(nav, axisId)) {
			zoomed = zoomed || navZoomed(nav);
			nav->magnifier->setBaseRect();
			nav->zoomer->setBaseRect();
		}
	}
	// reset() reaches every navigator and each one replots, so skip it when there is no
	// zoom to undo
	if(m_resetOnNewBase && zoomed) {
		Q_EMIT reset();
	}
}

void PlotNavigator::removeNavigators(QwtAxisId axisId, PlotChannel *channel)
{
	// remove axes if there aren't other channels using them
	bool found = false;

	for(PlotChannel *ch : *m_channels) {
		if((ch->xAxis()->axisId() == axisId) || (ch->yAxis()->axisId() == axisId)) {
			found = true;
		}
	}

	QList<Navigator *> toDelete;
	for(Navigator *nav : *m_navigators) {
		if(!found && ownsAxis(nav, axisId)) {
			toDelete.push_back(nav);
		}
	}

	for(Navigator *n : toDelete) {
		m_navigators->remove(n);
		delete n;
		m_axes->remove(axisId);
	}
}

void PlotNavigator::onReset()
{
	for(Navigator *nav : *m_navigators) {
		nav->history->clear();
		nav->lastOperation = navigationType::None;
	}
}

void PlotNavigator::onUndo()
{
	bool doReset = true;
	for(Navigator *nav : *m_navigators) {
		if(nav->history->length() > 1) {
			nav->history->pop();
			nav->zoomer->silentZoom(nav->history->top());
			doReset = false;
			Q_EMIT rectChanged(nav->history->top(), navigationType::None);
		}
	}

	if(doReset) {
		Q_EMIT reset();
	}
}

PlotMagnifier *PlotNavigator::createMagnifier(QwtAxisId axisId)
{
	PlotMagnifier *magnifier = new PlotMagnifier(m_plot);
	connect(this, &PlotNavigator::reset, magnifier, &PlotMagnifier::reset);

	if(axisId.isXAxis()) {
		magnifier->setXAxis(axisId);
		magnifier->setYAxisEn(false);
		magnifier->setEnabled(isXAxesEn() && isMagnifierEn());
	}
	if(axisId.isYAxis()) {
		magnifier->setYAxis(axisId);
		magnifier->setXAxisEn(false);
		magnifier->setEnabled(isYAxesEn() && isMagnifierEn());
	}
	magnifier->setBlockZoomResetEn(true);
	magnifier->setBounded(isBounded());
	magnifier->setPanModifier(m_magnifierPanModifier);
	magnifier->setZoomModifier(m_magnifierZoomModifier);

	return magnifier;
}

PlotZoomer *PlotNavigator::createZoomer(QwtAxisId axisId)
{
	PlotZoomer *zoomer = new PlotZoomer(m_plot);
	connect(this, &PlotNavigator::reset, zoomer, &PlotZoomer::reset);

	if(axisId.isXAxis()) {
		zoomer->setXAxis(axisId);
		zoomer->setYAxisEn(false);
		zoomer->setEnabled(isXAxesEn() && isZoomerEn());
	}
	if(axisId.isYAxis()) {
		zoomer->setYAxis(axisId);
		zoomer->setXAxisEn(false);
		zoomer->setEnabled(isYAxesEn() && isZoomerEn());
	}
	zoomer->setBlockZoomResetEn(true);
	zoomer->setDrawZoomRectEn(false);
	zoomer->setBounded(isBounded());
	zoomer->setMinimumZoom(0);

	return zoomer;
}

PlotNavigator::~PlotNavigator() {}

QSet<QwtAxisId> *PlotNavigator::axes() { return m_axes; }

QSet<PlotChannel *> *PlotNavigator::channels() { return m_channels; }

void PlotNavigator::addChannel(PlotChannel *channel)
{
	// insert axes if there aren't other channels already using them
	QwtAxisId axisId = channel->xAxis()->axisId();
	if(!m_axes->contains(axisId)) {
		m_axes->insert(axisId);
		addNavigators(axisId);
		setBaseRect(axisId);
	}

	axisId = channel->yAxis()->axisId();
	if(!m_axes->contains(axisId)) {
		m_axes->insert(axisId);
		addNavigators(axisId);
		setBaseRect(axisId);
	}

	m_channels->insert(channel);
	m_visibleZoomer->setEnabled(isZoomerEn());
}

void PlotNavigator::addAxis(PlotAxis *axis)
{
	QwtAxisId axisId = axis->axisId();
	// A repeat is a no-op: PlotWidget::addPlotAxis calls this for every axis and a caller
	// may still call it itself.
	if(m_axes->contains(axisId)) {
		return;
	}
	m_axes->insert(axisId);
	addNavigators(axisId);
	setBaseRect(axisId);

	// addNavigators() already follows the axis the plot widget knows by this id. Only an
	// axis it does not (e.g. one a WaterfallPlotWidget tracks itself) needs its own wire.
	if(!m_plotWidget || m_plotWidget->plotAxisFromId(axisId) != axis) {
		connect(axis, &PlotAxis::axisScaleUpdated, this, [this, axisId]() { onAxisScaleUpdated(axisId); });
	}
	m_visibleZoomer->setEnabled(isZoomerEn());
}

void PlotNavigator::removeAxis(PlotAxis *axis) { removeNavigators(axis->axisId(), nullptr); }

void PlotNavigator::removeChannel(PlotChannel *channel)
{
	// remove axes if there aren't other channels using them
	QwtAxisId xAxis = channel->xAxis()->axisId();
	QwtAxisId yAxis = channel->yAxis()->axisId();
	removeNavigators(xAxis, channel);
	removeNavigators(yAxis, channel);
	m_channels->remove(channel);

	if(m_channels->empty()) {
		m_visibleZoomer->setEnabled(false);
	}
}

bool PlotNavigator::isZoomed()
{
	for(Navigator *nav : *m_navigators) {
		if(navZoomed(nav)) {
			return true;
		}
	}
	return false;
}

void PlotNavigator::forcePan(QwtAxisId axisId, double factor)
{
	for(Navigator *nav : *m_navigators) {
		if((nav->magnifier->isXAxisEn() && nav->magnifier->getXAxis() == axisId) ||
		   (nav->magnifier->isYAxisEn() && nav->magnifier->getYAxis() == axisId)) {
			nav->magnifier->pan(factor);
		}
	}
}

void PlotNavigator::forceMagnify(QwtAxisId axisId, double factor, QPointF cursorPos)
{
	for(Navigator *nav : *m_navigators) {
		if((nav->magnifier->isXAxisEn() && nav->magnifier->getXAxis() == axisId) ||
		   (nav->magnifier->isYAxisEn() && nav->magnifier->getYAxis() == axisId)) {
			nav->magnifier->zoom(factor, cursorPos);
		}
	}
}

void PlotNavigator::forceZoom(QwtAxisId axisId, const QRectF &rect)
{
	for(Navigator *nav : *m_navigators) {
		if((nav->zoomer->isXAxisEn() && nav->zoomer->getXAxis() == axisId) ||
		   (nav->zoomer->isYAxisEn() && nav->zoomer->getYAxis() == axisId)) {
			nav->zoomer->zoom(rect);
		}
	}
}

void PlotNavigator::setZoomerXAxesEn(bool en)
{
	m_visibleZoomer->setXAxisEn(en);
	for(Navigator *nav : *m_navigators) {
		if(nav->zoomer->isXAxisEn()) {
			nav->zoomer->setEnabled(en);
		}
	}
}

void PlotNavigator::setZoomerYAxesEn(bool en)
{
	m_visibleZoomer->setYAxisEn(en);
	for(Navigator *nav : *m_navigators) {
		if(nav->zoomer->isYAxisEn()) {
			nav->zoomer->setEnabled(en);
		}
	}
}

void PlotNavigator::setXAxesEn(bool en)
{
	setZoomerXAxesEn(en);
	for(Navigator *nav : *m_navigators) {
		if(nav->magnifier->isXAxisEn()) {
			nav->magnifier->setEnabled(en);
		}
	}
}

bool PlotNavigator::isXAxesEn() { return m_visibleZoomer->isXAxisEn(); }

void PlotNavigator::setYAxesEn(bool en)
{
	setZoomerYAxesEn(en);
	for(Navigator *nav : *m_navigators) {
		if(nav->magnifier->isYAxisEn()) {
			nav->magnifier->setEnabled(en);
		}
	}
}

bool PlotNavigator::isYAxesEn() { return m_visibleZoomer->isYAxisEn(); }

bool PlotNavigator::isEnabled() { return m_en; }

void PlotNavigator::setEnabled(bool en)
{
	m_en = en;
	if(m_en) {
		canvas()->installEventFilter(this);
	} else {
		canvas()->removeEventFilter(this);
	}

	setMagnifierEn(en);
	setZoomerEn(en);
}

void PlotNavigator::setBaseRect(const QRectF &rect)
{
	for(Navigator *nav : *m_navigators) {
		nav->magnifier->setBaseRect(rect);
		nav->zoomer->setBaseRect(rect);
	}
}

void PlotNavigator::setBaseRect(QwtAxisId axisId)
{
	for(Navigator *nav : *m_navigators) {
		if(ownsAxis(nav, axisId)) {
			nav->magnifier->setBaseRect();
			nav->zoomer->setBaseRect();
		}
	}
}

void PlotNavigator::setBaseRect()
{
	for(Navigator *nav : *m_navigators) {
		nav->magnifier->setBaseRect();
		nav->zoomer->setBaseRect();
	}
}

void PlotNavigator::setBounded(bool bounded)
{
	m_visibleZoomer->setBounded(bounded);
	for(Navigator *nav : *m_navigators) {
		nav->magnifier->setBounded(bounded);
		nav->zoomer->setBounded(bounded);
	}
}

bool PlotNavigator::isBounded() { return m_visibleZoomer->isBoundEn(); }

void PlotNavigator::setHistoryEn(bool en) { m_historyEn = en; }

bool PlotNavigator::isHistoryEn() { return m_historyEn; }

void PlotNavigator::setMagnifierEn(bool en)
{
	m_magnifierEn = en;
	for(Navigator *nav : *m_navigators) {
		PlotMagnifier *mag = nav->magnifier;
		mag->setEnabled(en && ((mag->isXAxisEn() && isXAxesEn()) || (mag->isYAxisEn() && isYAxesEn())));
	}
}

bool PlotNavigator::isMagnifierEn() { return m_magnifierEn; }

void PlotNavigator::setZoomerEn(bool en)
{
	m_zoomerEn = en;
	m_visibleZoomer->setEnabled(en);
	for(Navigator *nav : *m_navigators) {
		PlotZoomer *zoom = nav->zoomer;
		zoom->setEnabled(en && ((zoom->isXAxisEn() && isXAxesEn()) || (zoom->isYAxisEn() && isYAxesEn())));
	}
}

void PlotNavigator::setMagnifierPanModifier(Qt::KeyboardModifier modifier)
{
	m_magnifierPanModifier = modifier;
	for(Navigator *nav : *m_navigators) {
		nav->magnifier->setPanModifier(modifier);
	}
}

void PlotNavigator::setMagnifierZoomModifier(Qt::KeyboardModifier modifier)
{
	m_magnifierZoomModifier = modifier;
	for(Navigator *nav : *m_navigators) {
		nav->magnifier->setZoomModifier(modifier);
	}
}

Qt::KeyboardModifier PlotNavigator::getMagnifierPanModifier() { return m_magnifierPanModifier; }

Qt::KeyboardModifier PlotNavigator::getMagnifierZoomModifier() { return m_magnifierZoomModifier; }

void PlotNavigator::setZoomerXModifier(Qt::KeyboardModifier modifier) { m_zoomerXModifier = modifier; }

void PlotNavigator::setZoomerYModifier(Qt::KeyboardModifier modifier) { m_zoomerYModifier = modifier; }

void PlotNavigator::setZoomerXYModifier(Qt::KeyboardModifier modifier) { m_zoomerXYModifier = modifier; }

Qt::KeyboardModifier PlotNavigator::getZoomerXModifier() { return m_zoomerXModifier; }

Qt::KeyboardModifier PlotNavigator::getZoomerYModifier() { return m_zoomerYModifier; }

Qt::KeyboardModifier PlotNavigator::getZoomerXYModifier() { return m_zoomerXYModifier; }

bool PlotNavigator::isZoomerEn() { return m_zoomerEn; }

void PlotNavigator::setAutoBaseEn(bool en) { m_autoBase = en; }

bool PlotNavigator::isAutoBaseEn() { return m_autoBase; }

void PlotNavigator::setResetOnNewBase(bool en) { m_resetOnNewBase = en; }

bool PlotNavigator::getResetOnNewBase() { return m_resetOnNewBase; }

void PlotNavigator::syncNavigators(PlotNavigator *pNav1, Navigator *nav1, PlotNavigator *pNav2, Navigator *nav2)
{
	// connect nav1 to nav2
	connect(nav1->zoomer, &PlotZoomer::zoomed, pNav2, [nav2, pNav2](const QRectF &rect) {
		nav2->zoomer->silentZoom(rect);
		pNav2->addRectToHistory(nav2, rect, navigationType::Zoom);
		Q_EMIT pNav2->rectChanged(rect, navigationType::Zoom);
	});
	connect(nav1->magnifier, &PlotMagnifier::zoomedRect, pNav2, [nav2, pNav2](const QRectF &rect) {
		nav2->zoomer->silentZoom(rect);
		pNav2->addRectToHistory(nav2, rect, navigationType::Magnify);
		Q_EMIT pNav2->rectChanged(rect, navigationType::Magnify);
	});
	connect(nav1->magnifier, &PlotMagnifier::pannedRect, pNav2, [nav2, pNav2](const QRectF &rect) {
		nav2->zoomer->silentZoom(rect);
		pNav2->addRectToHistory(nav2, rect, navigationType::Pan);
		Q_EMIT pNav2->rectChanged(rect, navigationType::Pan);
	});
	connect(pNav1, &PlotNavigator::reset, nav2->magnifier, &PlotMagnifier::reset);
	connect(pNav1, &PlotNavigator::reset, nav2->zoomer, &PlotZoomer::reset);

	// connect nav2 to nav1
	connect(nav2->zoomer, &PlotZoomer::zoomed, pNav1, [nav1, pNav1](const QRectF &rect) {
		nav1->zoomer->silentZoom(rect);
		pNav1->addRectToHistory(nav1, rect, navigationType::Zoom);
		Q_EMIT pNav1->rectChanged(rect, navigationType::Zoom);
	});
	connect(nav2->magnifier, &PlotMagnifier::zoomedRect, pNav1, [nav1, pNav1](const QRectF &rect) {
		nav1->zoomer->silentZoom(rect);
		pNav1->addRectToHistory(nav1, rect, navigationType::Magnify);
		Q_EMIT pNav1->rectChanged(rect, navigationType::Magnify);
	});
	connect(nav2->magnifier, &PlotMagnifier::pannedRect, pNav1, [nav1, pNav1](const QRectF &rect) {
		nav1->zoomer->silentZoom(rect);
		pNav1->addRectToHistory(nav1, rect, navigationType::Pan);
		Q_EMIT pNav1->rectChanged(rect, navigationType::Pan);
	});
	connect(pNav2, &PlotNavigator::reset, nav1->magnifier, &PlotMagnifier::reset);
	connect(pNav2, &PlotNavigator::reset, nav1->zoomer, &PlotZoomer::reset);
}

void PlotNavigator::syncPlotNavigatorSignals(PlotNavigator *pNav1, PlotNavigator *pNav2)
{
	connect(pNav1, &PlotNavigator::undo, pNav2, &PlotNavigator::onUndo);
	connect(pNav1, &PlotNavigator::reset, pNav2, &PlotNavigator::onReset);

	connect(pNav2, &PlotNavigator::undo, pNav1, &PlotNavigator::onUndo);
	connect(pNav2, &PlotNavigator::reset, pNav1, &PlotNavigator::onReset);
}

void PlotNavigator::syncPlotNavigatorAxes(PlotNavigator *pNav1, PlotNavigator *pNav2, QSet<QwtAxisId> *axes)
{
	for(Navigator *nav1 : *pNav1->navigators()) {
		if((nav1->magnifier->isXAxisEn() && axes->contains(nav1->magnifier->getXAxis())) ||
		   (nav1->magnifier->isYAxisEn() && axes->contains(nav1->magnifier->getYAxis()))) {
			for(Navigator *nav2 : *pNav2->navigators()) {
				if((nav2->magnifier->isXAxisEn() && axes->contains(nav2->magnifier->getXAxis())) ||
				   (nav2->magnifier->isYAxisEn() && axes->contains(nav2->magnifier->getYAxis()))) {
					syncNavigators(pNav1, nav1, pNav2, nav2);
				}
			}
		}
	}
}

// Sync plot navigators only on the specified axes
void PlotNavigator::syncPlotNavigators(PlotNavigator *pNav1, PlotNavigator *pNav2, QSet<QwtAxisId> *axes)
{
	syncPlotNavigatorSignals(pNav1, pNav2);
	syncPlotNavigatorAxes(pNav1, pNav2, axes);
}

// Sync plot navigators on all axes
// this will also work for axes added/removed later
void PlotNavigator::syncPlotNavigators(PlotNavigator *pNav1, PlotNavigator *pNav2)
{
	syncPlotNavigatorSignals(pNav1, pNav2);

	// sync axes shared by both navigators
	QSet<QwtAxisId> *axes = new QSet<QwtAxisId>(pNav1->axes()->begin(), pNav1->axes()->end());
	axes->intersect(*pNav2->axes());
	syncPlotNavigatorAxes(pNav1, pNav2, axes);

	// sync future axes
	connect(pNav1, &PlotNavigator::addedNavigator, pNav1, [pNav1, pNav2](Navigator *nav1) {
		for(Navigator *nav2 : *pNav2->navigators()) {
			if((nav1->magnifier->isXAxisEn() && nav2->magnifier->isXAxisEn() &&
			    nav1->magnifier->getXAxis() == nav2->magnifier->getXAxis()) ||
			   (nav1->magnifier->isYAxisEn() && nav2->magnifier->isYAxisEn() &&
			    nav1->magnifier->getYAxis() == nav2->magnifier->getYAxis())) {
				syncNavigators(pNav1, nav1, pNav2, nav2);
			}
		}
	});
	connect(pNav2, &PlotNavigator::addedNavigator, pNav2, [pNav1, pNav2](Navigator *nav2) {
		for(Navigator *nav1 : *pNav1->navigators()) {
			if((nav2->magnifier->isXAxisEn() && nav1->magnifier->isXAxisEn() &&
			    nav2->magnifier->getXAxis() == nav1->magnifier->getXAxis()) ||
			   (nav2->magnifier->isYAxisEn() && nav1->magnifier->isYAxisEn() &&
			    nav2->magnifier->getYAxis() == nav1->magnifier->getYAxis())) {
				syncNavigators(pNav2, nav2, pNav1, nav1);
			}
		}
	});
}

// Sync only the X-axis navigators between two navigators that may belong to
// different QwtPlot instances (and thus have different QwtAxisIds).
// Handles navigators added both now and in the future (e.g. when channels
// are added to a PlotWidget after construction).
void PlotNavigator::syncXNavigators(PlotNavigator *pNav1, PlotNavigator *pNav2)
{
	syncPlotNavigatorSignals(pNav1, pNav2);

	auto forward = [](PlotNavigator *src, PlotNavigator *dst) {
		auto link = [src, dst](Navigator *nav) {
			auto apply = [src, dst, nav](const QRectF &rect, navigationType type) {
				PlotChannel *ch = src->m_plotWidget ? src->m_plotWidget->selectedChannel() : nullptr;
				PlotAxis *x =
					ch ? ch->xAxis() : (src->m_plotWidget ? src->m_plotWidget->xAxis() : nullptr);
				if(x && nav->magnifier->getXAxis() != x->axisId()) {
					return;
				}
				for(Navigator *other : *dst->navigators()) {
					if(other->magnifier->isXAxisEn()) {
						other->zoomer->silentZoom(rect);
						dst->addRectToHistory(other, rect, type);
					}
				}
				Q_EMIT dst->rectChanged(rect, type);
			};
			if(!nav->magnifier->isXAxisEn()) {
				return;
			}
			connect(nav->zoomer, &PlotZoomer::zoomed, dst,
				[apply](const QRectF &rect) { apply(rect, navigationType::Zoom); });
			connect(nav->magnifier, &PlotMagnifier::zoomedRect, dst,
				[apply](const QRectF &rect) { apply(rect, navigationType::Magnify); });
			connect(nav->magnifier, &PlotMagnifier::pannedRect, dst,
				[apply](const QRectF &rect) { apply(rect, navigationType::Pan); });
		};
		for(Navigator *nav : *src->navigators()) {
			link(nav);
		}
		connect(src, &PlotNavigator::addedNavigator, dst, link);
		connect(src, &PlotNavigator::reset, dst, [dst]() {
			for(Navigator *other : *dst->navigators()) {
				if(other->magnifier->isXAxisEn()) {
					Q_EMIT other->magnifier->reset();
					Q_EMIT other->zoomer->reset();
				}
			}
		});
	};

	forward(pNav1, pNav2);
	forward(pNav2, pNav1);
}

void PlotNavigator::setResetButtonEn(bool en) { m_resetHover->setVisible(en); }

#include "moc_plotnavigator.cpp"
