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

#include "acqannotationchannel.h"

#include "acqaxis.h"
#include "acqchannelregistry.h"
#include "acqplot.h"

#include <core/acq_engine/datastore.h>

#include <gui/annotationcurve.h>
#include <gui/axishandle.h>
#include <gui/plotaxis.h>
#include <gui/plotaxishandle.h>
#include <gui/plotwidget.h>
#include <gui/style.h>
#include <gui/style_attributes.h>

#include <qwt_plot.h>
#include <qwt_scale_map.h>

#include <QMouseEvent>
#include <QToolTip>

using namespace scopy;
using namespace scopy::adc;

REGISTER_ACQ_CHANNEL_KIND(AcqAnnotationChannel, scopy::acq::ReprKind::Annotations)

AcqAnnotationChannel::AcqAnnotationChannel(const Args &args)
	: AcqChannel(args)
{
	m_hoverTimer.setSingleShot(true);
	m_hoverTimer.setInterval(250);
	connect(&m_hoverTimer, &QTimer::timeout, this, &AcqAnnotationChannel::showPendingTooltip);

	setColor(Style::getColor(json::theme::content_default));
}

AcqAnnotationChannel::~AcqAnnotationChannel() { detach(); }

PlotAxis *AcqAnnotationChannel::ownYAxis(AcqPlot *plot) { return plot ? plot->digitalAxis() : nullptr; }

void AcqAnnotationChannel::attachTo(AcqPlot *plot)
{
	if(!plot->plot() || m_item) {
		return;
	}
	PlotAxis *digAxis = yAxis() ? yAxis()->plotAxis() : plot->digitalAxis();
	if(!digAxis) {
		return;
	}

	m_plot = plot->plot();

	if(xAxis()) {
		xAxis()->setSourceFixed(true, tr("Decode bands are placed by sample number"));
	}

	m_handle = new PlotAxisHandle(m_plot.data(), digAxis);
	m_handle->handle()->setBarVisibility(BarVisibility::ON_HOVER);
	m_handle->handle()->setColor(color().isValid() ? color() : Style::getColor(json::theme::content_default));
	m_handle->handle()->setHandlePos(HandlePos::NORTH_OR_WEST);
	m_handle->handle()->setName(name());
	m_plot->addPlotAxisHandle(m_handle);

	m_handle->handle()->setVisible(true);
	m_handle->setPosition(plot->nextDigitalSlot());

	connect(m_handle.data(), &PlotAxisHandle::scalePosChanged, this, [this](double) {
		if(!m_plot.isNull() && m_plot->plot()) {
			m_plot->plot()->replot();
		}
	});

	PlotAxis *x = xAxis() ? xAxis()->plotAxis() : m_plot->xAxis();
	m_item = new AnnotationCurve(name(), x, digAxis, m_handle.data());
	m_item->setXTransform(xOffset(), xScale());
	m_item->attach(m_plot->plot());

	if(m_plot->plot() && m_plot->plot()->canvas()) {
		// Without tracking, MouseMove only arrives while a button is held.
		m_plot->plot()->canvas()->setMouseTracking(true);
	}

	connect(m_plot.data(), &PlotWidget::mouseMove, this, [this](const QMouseEvent *ev) {
		if(ev) {
			onCanvasMouseMove(ev->position().toPoint(), ev->globalPosition().toPoint());
		}
	});
}

void AcqAnnotationChannel::detachFrom()
{
	m_hoverTimer.stop();
	hideTip();

	// The QwtPlot may already be gone and have auto-detached the item; detaching again is a
	// use-after-free.
	if(m_plot.isNull()) {
		m_item = nullptr;
		m_handle = nullptr;
		return;
	}

	disconnect(m_plot.data(), &PlotWidget::mouseMove, this, nullptr);

	if(m_item) {
		AnnotationCurve *item = m_item;
		m_item = nullptr;
		item->detach();
		delete item;
	}

	if(!m_handle.isNull()) {
		PlotAxisHandle *h = m_handle.data();
		m_handle = nullptr;
		m_plot->removePlotAxisHandle(h);
		h->deleteLater();
	}
}

DepthNeed AcqAnnotationChannel::depthNeeded(int plotSize) const
{
	Q_UNUSED(plotSize)
	return DepthNeed::chunks(1);
}

void AcqAnnotationChannel::readData(scopy::acq::DataStore *store, int plotSize)
{
	Q_UNUSED(store)
	if(!m_item || m_plot.isNull()) {
		return;
	}

	requestWindowX(plotSize);

	const std::optional<QVector<scopy::acq::Annotation>> anns = latestAsFor<QVector<scopy::acq::Annotation>>(key());
	if(!anns) {
		m_item->clear();
		return;
	}

	QVector<AnnotationSpan> spans;
	spans.reserve(anns->size());
	for(const scopy::acq::Annotation &a : *anns) {
		AnnotationSpan s;
		s.startSample = a.startSample;
		s.endSample = a.endSample;
		s.klass = a.klass;
		s.text = a.text;
		spans.append(s);
	}

	m_item->setSampleCount(static_cast<quint64>(qMax(1, plotSize)));
	m_item->setAnnotations(spans);
}

void AcqAnnotationChannel::onXTransformChanged()
{
	if(m_item && !m_plot.isNull()) {
		m_item->setXTransform(xOffset(), xScale());
	}
}

PlotAxisHandle *AcqAnnotationChannel::handle() const { return m_handle.data(); }

int AcqAnnotationChannel::rowCount() const { return m_item && !m_plot.isNull() ? m_item->rowCount() : 0; }

void AcqAnnotationChannel::reset()
{
	if(m_item && !m_plot.isNull()) {
		m_item->clear();
	}
}

void AcqAnnotationChannel::onEnabledChanged(bool en)
{
	if(m_plot.isNull()) {
		return;
	}
	if(m_item) {
		m_item->setVisible(en);
		// QwtPlotItem::setVisible does not replot while autoReplot is off.
		if(m_plot->plot()) {
			m_plot->plot()->replot();
		}
	}
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setVisible(en);
	}
	if(!en) {
		m_hoverTimer.stop();
		hideTip();
	}
}

void AcqAnnotationChannel::onColorChanged(const QColor &c)
{
	if(m_plot.isNull()) {
		return;
	}
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setColor(c);
	}
}

void AcqAnnotationChannel::onNameChanged(const QString &n)
{
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setName(n);
	}
}

void AcqAnnotationChannel::hideTip()
{
	if(m_lastTip.isEmpty()) {
		return;
	}
	QToolTip::hideText();
	m_lastTip.clear();
	m_lastTipGlobal = QPoint();
}

void AcqAnnotationChannel::onCanvasMouseMove(QPoint canvasPos, QPoint globalPos)
{
	m_pendingCanvasPos = canvasPos;
	m_pendingGlobalPos = globalPos;

	const int dx = globalPos.x() - m_lastTipGlobal.x();
	const int dy = globalPos.y() - m_lastTipGlobal.y();
	// A tooltip appearing synthesises a MouseMove at the same position; hiding on it would loop.
	if(!m_lastTip.isEmpty() && (dx * dx + dy * dy) > 4) {
		hideTip();
	}

	m_hoverTimer.start();
}

void AcqAnnotationChannel::showPendingTooltip()
{
	if(!m_item || m_plot.isNull() || !m_plot->plot()) {
		return;
	}
	QWidget *cv = m_plot->plot()->canvas();
	if(!cv || !cv->underMouse()) {
		hideTip();
		return;
	}
	if(!m_item->isVisible()) {
		hideTip();
		return;
	}

	const QRectF canvasRect(0, 0, cv->width(), cv->height());
	const std::optional<AnnotationSpan> hit =
		m_item->hitTest(m_pendingCanvasPos, m_plot->plot()->canvasMap(m_item->xAxis()),
				m_plot->plot()->canvasMap(m_item->yAxis()), canvasRect);
	if(!hit) {
		hideTip();
		return;
	}

	QString tip;
	if(!hit->text.isEmpty()) {
		tip += QStringLiteral("<b>%1</b>").arg(hit->text.toHtmlEscaped());
	}
	if(!hit->klass.isEmpty()) {
		if(!tip.isEmpty()) {
			tip += QStringLiteral("<br/>");
		}
		tip += QStringLiteral("<i>%1</i>").arg(hit->klass.toHtmlEscaped());
	}
	QString range;
	if(hit->startSample == hit->endSample) {
		range = tr("sample %1").arg(hit->startSample);
	} else {
		range = tr("samples %1 – %2 (%3)")
				.arg(hit->startSample)
				.arg(hit->endSample)
				.arg(hit->endSample - hit->startSample);
	}
	if(!tip.isEmpty()) {
		tip += QStringLiteral("<br/>");
	}
	tip += QStringLiteral("<span style=\"color:%1;\">%2 · %3</span>")
		       .arg(Style::getColor(json::theme::content_silent).name(), name().toHtmlEscaped(), range);

	if(tip == m_lastTip) {
		return;
	}

	QToolTip::showText(m_pendingGlobalPos, tip);
	m_lastTip = tip;
	m_lastTipGlobal = m_pendingGlobalPos;
}

#include "moc_acqannotationchannel.cpp"
