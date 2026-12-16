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

#include "acqcurvechannel.h"

#include "acqaxis.h"
#include "acqchannelregistry.h"
#include "acqplot.h"

#include <core/acq_engine/datastore.h>

#include <gui/plotaxis.h>
#include <gui/plotchannel.h>
#include <gui/plotwidget.h>
#include <gui/widgets/menuplotchannelcurvestylecontrol.h>

#include <QPen>
#include <QVBoxLayout>

using namespace scopy;
using namespace scopy::adc;

// Any stream: toFloatView converts every numeric type, and returns empty for an
// annotation one — which readData below treats as "nothing to draw yet", so a curve
// pointed at a decoder's output is an empty curve rather than a refusal.
REGISTER_ACQ_CHANNEL_KIND(AcqCurveChannel, scopy::acq::ReprKind::Curve)

AcqCurveChannel::AcqCurveChannel(const Args &args)
	: AcqChannel(args)
	, m_kZero(0.0f)
{}

AcqCurveChannel::~AcqCurveChannel() { detach(); }

void AcqCurveChannel::attachTo(AcqPlot *plot)
{
	if(!plot->plot() || m_ch) {
		return;
	}
	m_plot = plot->plot();

	// The plot's axes for this channel's two sources, resolved by the base before it called
	// us and shared with every other channel reading the same source on the same side. See
	// the axis lifetime note in acqplot.h for why nothing here may delete one.
	PlotAxis *x = xAxis() ? xAxis()->plotAxis() : m_plot->xAxis();
	PlotAxis *y = yAxis() ? yAxis()->plotAxis() : m_plot->yAxis();
	m_ch = new PlotChannel(name(), QPen(color()), x, y, nullptr);

	// addPlotChannel() calls init(), which is what creates the QwtPlotCurve; the
	// PlotChannel constructor leaves it uninitialised. So nothing may call
	// setSamples() before this line.
	m_plot->addPlotChannel(m_ch);
}

void AcqCurveChannel::detachFrom()
{
	// The plot may already be gone: it and this channel are siblings under the
	// manager, so their destruction order is unspecified. Once the QwtPlot is
	// destroyed Qwt has auto-detached its items and touching them is a
	// use-after-free.
	if(m_plot.isNull()) {
		m_ch = nullptr;
		return;
	}
	if(!m_ch) {
		return;
	}

	// No autoscaler deregistration here any more: the autoscalers belong to the two
	// AcqAxis objects, and their destructors drop this channel — which the base runs
	// after this, in releaseAxes().

	PlotChannel *ch = m_ch;
	m_ch = nullptr; // before the call, so a re-entrant detach() is a no-op

	m_plot->removePlotChannel(ch);
	delete ch;

	// No showAxisLabels() re-assert here any more: removePlotChannel() now only hides
	// the Y axis when no remaining channel uses it (gui/src/plotwidget.cpp), so a
	// sibling's removal no longer takes the shared axis's labels away.
}

DepthNeed AcqCurveChannel::depthNeeded(int plotSize) const
{
	// One chunk past the window, and it is not slack: a trigger fire reads plotSize + extra
	// samples and keeps the first plotSize of them so the fired sample lands where the fire
	// says it does (TriggerProcessor::emitFire). Claiming only plotSize makes the store
	// return fewer samples than asked for, and truncateWindow then hands back a window
	// shifted left by the shortfall, with the marker on the wrong sample and nothing to say
	// so. Same claim as SimInstrumentController::claimPlotDepth.
	return DepthNeed::samples(static_cast<std::size_t>(qMax(1, plotSize)), /*extraChunks=*/1);
}

void AcqCurveChannel::readData(scopy::acq::DataStore *store, int plotSize)
{
	// The reads go through the base's windowFor()/windowFloatFor(), which serve a trigger
	// fire's own window when there is one and fall back to this store otherwise.
	Q_UNUSED(store)
	if(!m_ch || m_plot.isNull()) {
		return;
	}

	// Assign the member, then view it. Both m_live and m_scratch outlive the view,
	// and the view does not outlive this function.
	m_live = windowFor(key(), plotSize);
	const scopy::acq::FloatView y = scopy::acq::toFloatView(m_live, m_scratch);
	if(y.size <= 0) {
		blankCurve();
		return;
	}

	// One read for every mode. Sample index and time are no longer a special case: both
	// read the engine's ramp stream, which is written once per length change and so costs
	// this path nothing. Owned, not viewed — a second FloatView would share m_scratch
	// with the Y read above and one would overwrite the other.
	m_xData = windowFloatFor(xKey(), plotSize);
	if(m_xData.isEmpty()) {
		blankCurve();
		return;
	}

	// The window's own origin, taken before the right-anchor below narrows the view of it.
	// The index-based modes are measured from *this* — the start of the plot window — not
	// from the first sample that happens to have arrived, which is what makes the axis read
	// 0..plotSize-1 for the whole run instead of shrinking to the amount of data on hand.
	const float windowFirst = m_xData.constData()[0];

	// Right-anchor. A partial window comes back shorter rather than left-padded
	// (SampleBuffer::window), so with X at full width and Y still filling, the samples
	// that pair with Y are the *newest* ones. Without this the qMin below would take the
	// first y.size of X and draw the curve flush left. Applies to any X stream longer
	// than Y, not only the ramp.
	//
	// An offset rather than a remove(): the trim only picks *which* window slots the
	// samples occupy, and rebasing from windowFirst above keeps those slot numbers, so a
	// partial window's samples land in the right half of the window. Where the *axis* sits
	// is decided separately, at the bottom of this function. Not mutating m_xData also
	// spares a memmove of the whole window per frame.
	const int off = qMax(0, m_xData.size() - y.size);
	const float *xPtr = m_xData.constData() + off;
	int xCount = m_xData.size() - off;

	// Hoisted above the copy below because the axis range at the bottom needs the same
	// scale: one factor, one place it is decided.
	const AcqAxis::Source::Mode mode = xAxis() ? xAxis()->mode() : AcqAxis::Source::Mode::Stream;
	const double rate = sampleRate() > 0.0 ? sampleRate() : 1.0;
	// A transform set by the owner places the sample index on its own X, as on a digital
	// channel: slot * scale + offset.
	const bool transformed = isXTransformed() && mode == AcqAxis::Source::Mode::SampleIndex;
	const float scale = transformed		      ? static_cast<float>(xScale())
		: mode == AcqAxis::Source::Mode::Time ? static_cast<float>(1.0 / rate)
						      : 1.0f;
	const double offset = transformed ? xOffset() : 0.0;

	// The two index-based modes are affine transforms of that window, cached so the pass
	// runs on a width/rate change rather than per frame.
	if(mode != AcqAxis::Source::Mode::Stream &&
	   !(mode == AcqAxis::Source::Mode::SampleIndex && windowFirst == 0.0f && !transformed)) {
		// The common sample-index case — plotSize == ramp length, so the window already
		// starts at 0 — is excluded above and uses the store's vector with no copy. Note
		// that this now covers a partially-filled window too: the tail of a ramp starting
		// at 0 already carries the slot numbers we want.
		//
		// Time is the same window over the rate, so it is measured from the start of the
		// plot window as well: a filling window reads (plotSize-n)/rate..(plotSize-1)/rate.
		if(m_derivedMode != static_cast<int>(mode) || m_derivedSize != xCount ||
		   m_derivedFirst != windowFirst || !qFuzzyCompare(m_derivedRate, double(scale)) ||
		   m_derivedOffset != offset) {
			m_derivedX.resize(xCount);
			for(int i = 0; i < xCount; ++i) {
				m_derivedX[i] = static_cast<float>((xPtr[i] - windowFirst) * scale + offset);
			}
			m_derivedMode = static_cast<int>(mode);
			m_derivedSize = xCount;
			m_derivedFirst = windowFirst;
			m_derivedRate = scale;
			m_derivedOffset = offset;
		}
		xPtr = m_derivedX.constData();
		xCount = m_derivedX.size();
	}

	const int n = qMin(y.size, xCount);
	if(n <= 0) {
		blankCurve();
		return;
	}

	// copy=false: Qwt borrows the members' buffers until the next setSamples. Y points
	// into m_live (or m_scratch), X into m_xData or m_derivedX — all members, none
	// touched again before this channel's next readData() or reset().
	m_ch->setSamples(xPtr, y.data, static_cast<size_t>(n), false);

	// Buffer markers. The starts are Y-window indices and the curve pairs y[i] with
	// xPtr[i], so xPtr[] is their X in every mode.
	AcqPlot *owner = plotOwner();
	if(owner && owner->wantsBufferEdges(this)) {
		QVector<double> edges;
		if(const auto starts = bufferStartsFor(key(), y.size)) {
			edges.append(xPtr[0]);
			for(int p : *starts) {
				if(p < n) {
					edges.append(xPtr[p]);
				}
			}
			edges.append(xPtr[n - 1]);
		}
		owner->setBufferEdges(this, edges);
	}

	// The X range. Set here rather than by the manager for every mode, sample index
	// included, which is what fixes retargeting an axis *back* to sample index: that used
	// to leave the previous stream's range in place until the reader touched the plot-width
	// spinbox. Its own axis now, not a shared one, so two curves against two different X
	// sources on one plot each get their own scale. requestInterval() drops repeats,
	// degenerate ranges and everything while autoscale is on, so this cannot undo the
	// reader's zoom or fight the autoscaler, and costs one comparison per frame once the
	// range settles.
	if(xAxis()) {
		if(mode == AcqAxis::Source::Mode::Stream) {
			// Only the stream's contents can say what range it covers. First and last
			// rather than min/max: an FFT's bins are monotonic, and scanning every
			// sample per frame to learn that would cost more than the axis is worth.
			xAxis()->requestInterval(xPtr[0], xPtr[n - 1]);
		} else {
			// The window, deliberately not the data in it: for the index-based modes
			// the range *is* the plot window, so it is known without reading a sample
			// and does not move while history fills. A partial window then leaves the
			// left of the plot empty and the curve grows leftwards, rather than the
			// axis rescaling on every frame.
			//
			// m_xData's size, not plotSize: this is the untrimmed window, so if the
			// ramp is ever shorter than the plot asked for, the axis matches the X
			// values that actually exist instead of promising a range no sample reaches.
			xAxis()->requestInterval(offset, offset + static_cast<double>(m_xData.size() - 1) * scale);
		}
	}
}

void AcqCurveChannel::reset()
{
	// Blank first: the curve borrows the buffers cleared below.
	blankCurve();

	// Drop every cached window so no prior-run buffer is reachable on the next cycle.
	m_live = scopy::acq::SampleVariant{};
	m_scratch.clear();
	m_xData.clear();
	m_derivedX.clear();
	m_derivedMode = -1;
}

void AcqCurveChannel::blankCurve()
{
	if(!m_ch || m_plot.isNull()) {
		return;
	}
	// A dummy pointer with size 0, not nullptr: some Qwt paths dereference the data
	// pointer even for empty ranges.
	m_ch->setSamples(&m_kZero, &m_kZero, 0, false);
	if(AcqPlot *owner = plotOwner()) {
		owner->setBufferEdges(this, {});
	}
}

QWidget *AcqCurveChannel::createKindSettings(QWidget *parent)
{
	// attach() must have run: the curve-style control binds to the PlotChannel.
	// AcqChannel::createSettingsPage is called after attach, so this holds — but a null
	// return is better than half a page.
	//
	// No Y range control, no AUTOSCALE switch and no PlotAutoscaler here any more: all
	// three are the same four controls on both sides, so they live in AcqAxis and the
	// base puts them on the page for X and Y alike.
	if(!m_ch) {
		return nullptr;
	}

	QWidget *w = new QWidget(parent);
	QVBoxLayout *lay = new QVBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);

	scopy::gui::MenuPlotChannelCurveStyleControl *style = new scopy::gui::MenuPlotChannelCurveStyleControl(w);
	style->addChannels(m_ch);

	lay->addWidget(style);

	return w;
}

void AcqCurveChannel::onEnabledChanged(bool en)
{
	if(!m_ch || m_plot.isNull()) {
		return;
	}
	if(en) {
		m_ch->enable();
	} else {
		m_ch->disable();
	}

	// Deregister from both autoscalers while disabled. PlotChannel::disable() only
	// detaches the curve — its samples stay (gui/src/plotchannel.cpp:63-83) — and
	// PlotAutoscaler::autoscale() walks its channel list reading curve data without
	// checking isEnabled(), so a switched-off curve would otherwise keep dragging the
	// axis to its last window. This keeps the target pointer — so the AUTOSCALE switch
	// still exists on the settings page — and only takes it out of the autoscaler's
	// list.
	if(xAxis()) {
		xAxis()->setAutoscaleChannelActive(en);
	}
	if(yAxis()) {
		yAxis()->setAutoscaleChannelActive(en);
	}
}

void AcqCurveChannel::onColorChanged(const QColor &c)
{
	if(m_ch && !m_plot.isNull()) {
		m_ch->setColor(c);
	}
}

void AcqCurveChannel::onNameChanged(const QString &n)
{
	if(m_ch && !m_plot.isNull()) {
		m_ch->setName(n);
	}
}

void AcqCurveChannel::onPlotAxisChanged(bool horizontal, PlotAxis *axis)
{
	if(!m_ch || m_plot.isNull() || !axis) {
		return;
	}
	// Through the plot widget rather than PlotChannel::setXAxis directly: the navigator and
	// the tracker hold the channel by its axis pair and have to be re-registered.
	if(horizontal) {
		m_plot->plotChannelChangeXAxis(m_ch, axis);
	} else {
		m_plot->plotChannelChangeYAxis(m_ch, axis);
	}
}

void AcqCurveChannel::onSampleRateChanged(double sr)
{
	Q_UNUSED(sr)
	// The divisor of the time axis, so the cached seconds vector is now stale. The tuple
	// check in readData() would catch this on its own; invalidating here keeps the cache's
	// inputs explicit rather than relying on the rate being compared.
	m_derivedMode = -1;
}

#include "moc_acqcurvechannel.cpp"
