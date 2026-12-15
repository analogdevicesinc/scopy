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

#include "acqdigitalchannel.h"

#include <core/acq_engine/digitalcurveitem.h>
#include "acqaxis.h"
#include "acqchannelregistry.h"
#include "acqplot.h"

#include <core/acq_engine/datastore.h>

#include <gui/axishandle.h>
#include <gui/plotaxis.h>
#include <gui/plotaxishandle.h>
#include <gui/plotwidget.h>
#include <gui/style.h>
#include <gui/style_attributes.h>

#include <qwt_plot.h>

using namespace scopy;
using namespace scopy::adc;

REGISTER_ACQ_CHANNEL_KIND(AcqDigitalChannel, scopy::acq::ReprKind::Digital)

AcqDigitalChannel::AcqDigitalChannel(const Args &args)
	: AcqChannel(args)
{}

AcqDigitalChannel::~AcqDigitalChannel() { detach(); }

PlotAxis *AcqDigitalChannel::ownYAxis(AcqPlot *plot) { return plot ? plot->digitalAxis() : nullptr; }

void AcqDigitalChannel::attachTo(AcqPlot *plot)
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
		xAxis()->setSourceFixed(true, tr("Logic tracks are placed by sample number"));
	}

	m_handle = new PlotAxisHandle(m_plot.data(), digAxis);
	m_handle->handle()->setBarVisibility(BarVisibility::ON_HOVER);
	m_handle->handle()->setColor(color().isValid() ? color() : Style::getColor(json::theme::content_silent));
	m_handle->handle()->setHandlePos(HandlePos::NORTH_OR_WEST);
	m_handle->handle()->setName(name());
	m_plot->addPlotAxisHandle(m_handle);

	// AxisHandle parents itself to the canvas and filters its events: do not reparent, resize or
	// raise it, or it gets clipped on resize.
	m_handle->handle()->setVisible(true);
	m_handle->setPosition(plot->nextDigitalSlot());

	connect(m_handle.data(), &PlotAxisHandle::scalePosChanged, this, [this](double) {
		if(!m_plot.isNull() && m_plot->plot()) {
			m_plot->plot()->replot();
		}
	});

	PlotAxis *x = xAxis() ? xAxis()->plotAxis() : m_plot->xAxis();
	m_item = new scopy::acq::DigitalCurveItem(name(), x, digAxis, m_handle.data());
	m_item->setColor(color());
	m_item->setXTransform(xOffset(), xScale());
	m_item->setHeight(m_heightPx);
	m_item->setShowSamples(m_showSamples);
	m_item->attach(m_plot->plot());
}

void AcqDigitalChannel::detachFrom()
{
	// The QwtPlot may already be gone and have auto-detached the item; detaching again is a
	// use-after-free.
	if(m_plot.isNull()) {
		m_item = nullptr;
		m_handle = nullptr;
		return;
	}

	if(m_item) {
		scopy::acq::DigitalCurveItem *item = m_item;
		m_item = nullptr;
		item->detach();
		delete item;
	}

	if(!m_handle.isNull()) {
		PlotAxisHandle *h = m_handle.data();
		m_handle = nullptr;
		m_plot->removePlotAxisHandle(h);
		// The handle's event filter may be mid-dispatch on the canvas.
		h->deleteLater();
	}
}

DepthNeed AcqDigitalChannel::depthNeeded(int plotSize) const
{
	return DepthNeed::samples(static_cast<std::size_t>(qMax(1, plotSize)), m_triggerHeadroom ? 1 : 0);
}

void AcqDigitalChannel::setTriggerHeadroom(bool on)
{
	if(m_triggerHeadroom != on) {
		m_triggerHeadroom = on;
		requestReclaim();
	}
}

void AcqDigitalChannel::readData(scopy::acq::DataStore *store, int plotSize)
{
	Q_UNUSED(store)
	if(!m_item || m_plot.isNull()) {
		return;
	}

	// Before the data checks: an empty window must still leave the scale spanning the plot.
	requestWindowX(plotSize);

	const QVector<quint8> bits = scopy::acq::toBits(windowFor(key(), plotSize));
	if(bits.isEmpty()) {
		if(AcqPlot *owner = plotOwner()) {
			owner->setBufferEdges(this, {});
		}
		return;
	}

	// plotSize, not bits.size(): keeps a partial window aligned with the analog curves.
	m_item->setSampleCount(static_cast<quint64>(qMax(1, plotSize)));
	m_item->setSamples(bits);

	AcqPlot *owner = plotOwner();
	if(owner && owner->wantsBufferEdges(this)) {
		const double stride = static_cast<double>(qMax(1, plotSize)) / static_cast<double>(bits.size());
		auto toX = [&](double i) { return xOffset() + i * stride * xScale(); };
		QVector<double> edges;
		if(const auto starts = bufferStartsFor(key(), bits.size())) {
			edges.append(toX(0.0));
			for(int p : *starts) {
				edges.append(toX(p));
			}
			edges.append(toX(bits.size() - 1));
		}
		owner->setBufferEdges(this, edges);
	}
}

void AcqDigitalChannel::onXTransformChanged()
{
	if(m_item && !m_plot.isNull()) {
		m_item->setXTransform(xOffset(), xScale());
	}
}

PlotAxisHandle *AcqDigitalChannel::handle() const { return m_handle.data(); }

void AcqDigitalChannel::setTraceHeight(int px)
{
	m_heightPx = px;
	if(m_item && !m_plot.isNull()) {
		m_item->setHeight(px);
	}
}

void AcqDigitalChannel::setShowSamples(bool on)
{
	m_showSamples = on;
	if(m_item && !m_plot.isNull()) {
		m_item->setShowSamples(on);
	}
}

void AcqDigitalChannel::reset()
{
	if(m_item && !m_plot.isNull()) {
		m_item->clear();
	}
}

void AcqDigitalChannel::onEnabledChanged(bool en)
{
	if(m_plot.isNull()) {
		return;
	}
	if(m_item) {
		m_item->setVisible(en);
	}
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setVisible(en);
	}
}

void AcqDigitalChannel::onColorChanged(const QColor &c)
{
	if(m_plot.isNull()) {
		return;
	}
	if(m_item) {
		m_item->setColor(c);
	}
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setColor(c);
	}
}

void AcqDigitalChannel::onNameChanged(const QString &n)
{
	if(!m_handle.isNull() && m_handle->handle()) {
		m_handle->handle()->setName(n);
	}
}

#include "moc_acqdigitalchannel.cpp"
