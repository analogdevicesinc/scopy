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

#include "fftplotmanagersettings.h"
#include <gui/widgets/menusectionwidget.h>
#include <gui/widgets/menucollapsesection.h>
#include <gui/widgets/menuheader.h>
#include <gui/stylehelper.h>
#include <grtimechannelcomponent.h>
#include <style.h>

namespace scopy {
namespace adc {

FFTPlotManagerSettings::FFTPlotManagerSettings(FFTPlotManager *mgr, QWidget *parent)
	: QWidget(parent)
	, ToolComponent()
	, m_sampleRateAvailable(false)
{
	m_plotManager = mgr;
	auto *w = createMenu(this);
	QVBoxLayout *lay = new QVBoxLayout(parent);
	lay->addWidget(w);
	lay->setSpacing(0);
	lay->setMargin(0);
	setLayout(lay);
	m_samplingInfo.bufferSize = 32;
	m_samplingInfo.plotSize = 32;
	m_samplingInfo.complexMode = false;
	m_samplingInfo.freqOffset = 0;
	m_samplingInfo.sampleRate = 1;
	m_samplingInfo.startingPoint = 0;
}

FFTPlotManagerSettings::~FFTPlotManagerSettings() {}

QWidget *FFTPlotManagerSettings::createMenu(QWidget *parent)
{
	m_pen = QPen(Style::getAttribute(json::theme::interactive_primary_idle));
	m_menu = new MenuWidget("FFT PLOT", m_pen, parent);

	QWidget *xaxismenu = createXAxisMenu(m_menu);

	m_addPlotBtn = new QPushButton("Add Plot", this);
	StyleHelper::BasicButton(m_addPlotBtn, "AddPlotButton");

	connect(m_addPlotBtn, &QPushButton::clicked, this, &FFTPlotManagerSettings::newPlot);

	connect(m_plotManager, &PlotManager::plotRemoved, this, [=](uint32_t uuid) {
		FFTPlotComponent *plt = m_plotManager->plot(uuid);
		removePlot(plt);
	});

	connect(this, &FFTPlotManagerSettings::samplingInfoChanged, this, [=](SamplingInfo s) {
		for(auto p : m_plotManager->plots()) {
			auto tpc = dynamic_cast<FFTPlotComponent *>(p);
			if(tpc) {
				tpc->fftPlotInfo()->setShowSPS(m_xModeCb->combo()->currentData().toInt() !=
							       XMODE_SAMPLES);
				tpc->fftPlotInfo()->update(s);
				tpc->waterfallPlot()->updateYAxis();
			}
		}
	});

	m_plotSection = new MenuSectionWidget(this);
	m_plotCb = new MenuCombo("Plot Settings", m_plotSection);
	m_plotSection->contentLayout()->addWidget(m_plotCb);

	m_plotStack = new MapStackedWidget(this);
	m_plotStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	m_menu->add(xaxismenu, "xaxis");
	m_menu->add(m_plotSection);
	m_menu->add(m_plotStack);

	connect(m_plotCb->combo(), qOverload<int>(&QComboBox::currentIndexChanged), this,
		[=](int idx) { m_plotStack->show(QString(m_plotCb->combo()->currentData().toInt())); });

	m_menu->add(m_addPlotBtn, "add", gui::MenuWidget::MA_BOTTOMLAST);

	return m_menu;
}

QWidget *FFTPlotManagerSettings::createXAxisMenu(QWidget *parent)
{
	MenuSectionCollapseWidget *section = new MenuSectionCollapseWidget("X-AXIS", MenuCollapseSection::MHCW_NONE,
									   MenuCollapseSection::MHW_BASEWIDGET, parent);

	m_bufferSizeSpin = new MenuSpinbox("FFT Size", 16, "samples", 0, 4000000, true, false, section);
	m_bufferSizeSpin->setScaleRange(1, 1);
	connect(m_bufferSizeSpin, &MenuSpinbox::valueChanged, this, [=](double val) { setBufferSize((uint32_t)val); });

	QWidget *xMinMax = new QWidget(section);
	QHBoxLayout *xMinMaxLayout = new QHBoxLayout(xMinMax);
	xMinMaxLayout->setMargin(0);
	xMinMaxLayout->setSpacing(10);
	xMinMax->setLayout(xMinMaxLayout);

	m_xmin = new MenuSpinbox("XMin", 0, "samples", -DBL_MAX, DBL_MAX, true, false, xMinMax);
	m_xmin->setIncrementMode(gui::MenuSpinbox::IS_FIXED);

	m_xmax = new MenuSpinbox("XMax", 0, "samples", -DBL_MAX, DBL_MAX, true, false, xMinMax);
	m_xmax->setIncrementMode(gui::MenuSpinbox::IS_FIXED);

	connect(m_xmin, &MenuSpinbox::valueChanged, this,
		[=](double min) { m_plotManager->setXInterval(m_xmin->value(), m_xmax->value()); });
	connect(m_xmax, &MenuSpinbox::valueChanged, this,
		[=](double max) { m_plotManager->setXInterval(m_xmin->value(), m_xmax->value()); });

	xMinMaxLayout->addWidget(m_xmin);
	xMinMaxLayout->addWidget(m_xmax);

	m_xModeCb = new MenuCombo("XMODE", section);
	InfoIconWidget::addHoveringInfoToWidget(m_xModeCb->label(),
						"Set X axis scaling mode\nThis does not affect the data", m_xModeCb);
	auto xcb = m_xModeCb->combo();

	xcb->addItem("Samples", XMODE_SAMPLES);
	xcb->addItem("Frequency - override samplerate", XMODE_OVERRIDE);

	connect(xcb, qOverload<int>(&QComboBox::currentIndexChanged), this, [=](int idx) { applyXMode(idx); });

	m_sampleRateSpin = new MenuSpinbox("Sample Rate", 1, "Hz", 1, DBL_MAX, true, false, section);
	m_sampleRateSpin->setIncrementMode(MenuSpinbox::IS_125);
	InfoIconWidget::addHoveringInfoToWidget(
		m_sampleRateSpin->label(),
		"Controls how the X-axis is scaled when in Time XMode\nThis only affects the x scale, not the data",
		section);

	m_sampleRateSpin->setValue(10);
	m_sampleRateSpin->setEnabled(false);
	connect(m_sampleRateSpin, &MenuSpinbox::valueChanged, this, [=](double val) { setSampleRate(val); });

	m_freqOffsetSpin = new MenuSpinbox("Frequency Offset", 1, "Hz", 0, DBL_MAX, true, false, section);
	InfoIconWidget::addHoveringInfoToWidget(m_freqOffsetSpin->label(),
						"Offsets all channels' X axis by set amout of Hz", m_freqOffsetSpin);
	m_freqOffsetSpin->setIncrementMode(MenuSpinbox::IS_125);

	m_freqOffsetSpin->setValue(0);
	m_freqOffsetSpin->setEnabled(false);
	connect(m_freqOffsetSpin, &MenuSpinbox::valueChanged, this, [=](double val) { setFreqOffset(val); });
	connect(this, &FFTPlotManagerSettings::samplingInfoChanged, this, [=](SamplingInfo p) {
		m_freqOffsetSpin->setValue(m_samplingInfo.freqOffset);
		m_sampleRateSpin->setValue(m_samplingInfo.sampleRate);
		m_bufferSizeSpin->setValue(m_samplingInfo.bufferSize);
	});

	section->contentLayout()->setSpacing(10);

	section->contentLayout()->addWidget(m_bufferSizeSpin);
	section->contentLayout()->addWidget(xMinMax);
	section->contentLayout()->addWidget(m_xModeCb);
	section->contentLayout()->addWidget(m_sampleRateSpin);
	section->contentLayout()->addWidget(m_freqOffsetSpin);
	section->contentLayout()->setSpacing(10);

	return section;
}

FFTPlotManagerSettings::XMode FFTPlotManagerSettings::xMode() const
{
	QComboBox *cb = m_xModeCb->combo();
	return static_cast<XMode>(cb->itemData(cb->currentIndex()).toInt());
}

bool FFTPlotManagerSettings::setXMode(XMode mode)
{
	QComboBox *cb = m_xModeCb->combo();
	int idx = cb->findData(mode);
	if(idx < 0) {
		return false;
	}
	// Keep the combo in sync without relying on its signal: when it is already on idx no
	// signal is emitted, and the plots must still be updated.
	QSignalBlocker blocker(cb);
	cb->setCurrentIndex(idx);
	blocker.unblock();
	applyXMode(idx);
	return true;
}

void FFTPlotManagerSettings::applyXMode(int idx)
{
	for(PlotComponent *plt : m_plotManager->plots()) {
		if(auto p = dynamic_cast<FFTPlotComponent *>(plt)) {
			updateXMode(idx, p->fftPlot()->xAxis(), p->waterfallPlot()->xAxis());
		}
	}
}

void FFTPlotManagerSettings::updateXMode(int mode, PlotAxis *fftAxis, PlotAxis *waterfallAxis)
{
	QComboBox *xcb = m_xModeCb->combo();
	m_sampleRateSpin->setVisible(false);
	m_freqOffsetSpin->setVisible(false);

	if(xcb->itemData(mode) == XMODE_SAMPLES) {
		m_xmin->setUnit("samples");
		m_xmax->setUnit("samples");
		m_plotManager->setXUnit("samples");
		m_sampleRateSpin->setValue(m_samplingInfo.bufferSize);

		fftAxis->scaleDraw()->setUnitType("");
		fftAxis->scaleDraw()->setFloatPrecision(3);
		fftAxis->scaleDraw()->setUnitsEnabled(false);
		fftAxis->getFormatter()->setTwoDecimalMode(false);
		waterfallAxis->setUnits("samples");
	}

	if(xcb->itemData(mode) == XMODE_TIME) {
		m_xmin->setUnit("Hz");
		m_xmax->setUnit("Hz");
		m_plotManager->setXUnit("Hz");
		m_sampleRateSpin->setVisible(true);
		m_sampleRateSpin->setEnabled(false);
		m_sampleRateSpin->setValue(readSampleRate());
		m_freqOffsetSpin->setVisible(true);
		m_freqOffsetSpin->setEnabled(true);

		fftAxis->scaleDraw()->setUnitType("Hz");
		fftAxis->scaleDraw()->setUnitsEnabled(true);
		fftAxis->scaleDraw()->setFloatPrecision(3);
		fftAxis->getFormatter()->setTwoDecimalMode(false);
		waterfallAxis->setUnits("Hz");
	}
	if(xcb->itemData(mode) == XMODE_OVERRIDE) {
		m_xmin->setUnit("Hz");
		m_xmax->setUnit("Hz");
		m_plotManager->setXUnit("Hz");
		m_sampleRateSpin->setVisible(true);
		m_sampleRateSpin->setEnabled(true);
		m_sampleRateSpin->setValue(readSampleRate());
		m_freqOffsetSpin->setVisible(true);
		m_freqOffsetSpin->setEnabled(true);

		fftAxis->scaleDraw()->setUnitType("Hz");
		fftAxis->scaleDraw()->setUnitsEnabled(true);
		fftAxis->scaleDraw()->setFloatPrecision(3);
		fftAxis->getFormatter()->setTwoDecimalMode(false);
		waterfallAxis->setUnits("Hz");
	}
	updateXAxis();
	m_plotManager->updateAxisScales();
}

void FFTPlotManagerSettings::onInit()
{
	m_bufferSizeSpin->setValue(4096);
	m_sampleRateSpin->setValue(1);
	m_xmin->setValue(0);
	m_xmax->setValue(400);
	// The combo already starts on XMODE_SAMPLES, so setCurrentIndex(0) emitted nothing and
	// the axis units were never applied. setXMode() applies regardless.
	setXMode(XMODE_SAMPLES);

	m_sampleRateSpin->setVisible(false);
	m_freqOffsetSpin->setVisible(false);
}

void FFTPlotManagerSettings::updateXAxis()
{

	double min = 0;
	double max = 0;

	QComboBox *cb = m_xModeCb->combo();

	if(cb->itemData(cb->currentIndex()) == XMODE_TIME) {
		max = m_samplingInfo.sampleRate;
	} else if(cb->itemData(cb->currentIndex()) == XMODE_OVERRIDE) {
		max = m_sampleRateSpin->value();
	} else {
		max = m_samplingInfo.bufferSize;
	}

	if(m_samplingInfo.complexMode) {
		min = -max;
	} else {
		min = 0;
	}

	min = m_samplingInfo.freqOffset + min / 2;
	max = m_samplingInfo.freqOffset + max / 2;

	m_xmin->setValue(min);
	m_xmax->setValue(max);

	for(auto p : m_plotManager->plots()) {
		if(auto tpc = dynamic_cast<FFTPlotComponent *>(p))
			tpc->waterfallPlot()->setFrequencyRange(min, max);
	}
}

MenuWidget *FFTPlotManagerSettings::menu() { return m_menu; }

void FFTPlotManagerSettings::onStart()
{
	QComboBox *cb = m_xModeCb->combo();

	if(cb->itemData(cb->currentIndex()) == XMODE_TIME) {
		double sr = m_sampleRateSpin->value();
		setSampleRate(sr);
	}

	Q_EMIT samplingInfoChanged(m_samplingInfo);
	updateXAxis();
}

FFTPlotComponent *FFTPlotManagerSettings::newPlot()
{
	QStringList names;
	for(PlotComponent *p : m_plotManager->plots()) {
		names.append(p->name());
	}
	int n = m_plotManager->plots().count();
	while(names.contains("Frequency Plot " + QString::number(n))) {
		n++;
	}
	uint32_t uuid = m_plotManager->addPlot("Frequency Plot " + QString::number(n));
	FFTPlotComponent *plt = m_plotManager->plot(uuid);
	addPlot(plt);
	return plt;
}

void FFTPlotManagerSettings::addPlot(FFTPlotComponent *p)
{
	QWidget *plotMenu = p->plotMenu();

	connect(p, &FFTPlotComponent::nameChanged, this, [=](QString newName) {
		int idx = m_plotCb->combo()->findData(p->uuid());
		m_plotCb->combo()->setItemText(idx, newName);
	});
	m_plotCb->combo()->addItem(p->name(), p->uuid());
	m_plotStack->add(QString(p->uuid()), plotMenu);
	// m_menu->add(plotMenu, p->name() + QString(p->uuid()), gui::MenuWidget::MA_TOPLAST);
	setPlotComboVisible();

	connect(p->plotMenu(), &FFTPlotComponentSettings::requestSettings, this, [=]() {
		int idx = m_plotCb->combo()->findData(p->uuid());
		m_plotCb->combo()->setCurrentIndex(idx);
		m_menu->scrollTo(m_plotCb);
		Q_EMIT requestOpenMenu();
	});

	// Connect complex mode changes to the plot settings
	connect(this, &FFTPlotManagerSettings::samplingInfoChanged, p->plotMenu(),
		[=](SamplingInfo info) { p->plotMenu()->setComplexMode(info.complexMode); });

	// Set initial complex mode state
	p->plotMenu()->setComplexMode(m_samplingInfo.complexMode);

	updateXMode(m_xModeCb->combo()->currentIndex(), p->fftPlot()->xAxis(), p->waterfallPlot()->xAxis());
}

void FFTPlotManagerSettings::setPlotComboVisible()
{
	bool visible = m_plotCb->combo()->count() > 1;
	m_plotSection->setVisible(visible);
}

void FFTPlotManagerSettings::removePlot(FFTPlotComponent *p)
{
	QWidget *plotMenu = p->plotMenu();
	// m_menu->remove(plotMenu);
	int idx = m_plotCb->combo()->findData(p->uuid());
	m_plotCb->combo()->removeItem(idx);
	m_plotStack->remove(QString(p->uuid()));

	setPlotComboVisible();
}

void FFTPlotManagerSettings::addChannel(ChannelComponent *c)
{
	m_channels.append(c);
	SampleRateProvider *srp = dynamic_cast<SampleRateProvider *>(c);
	if(srp) {
		addSampleRateProvider(srp);
	}
	c->setSamplingInfo(m_samplingInfo);
}

void FFTPlotManagerSettings::removeChannel(ChannelComponent *c)
{
	m_channels.removeAll(c);
	SampleRateProvider *srp = dynamic_cast<SampleRateProvider *>(c);
	if(srp) {
		removeSampleRateProvider(srp);
	}
}

void FFTPlotManagerSettings::addSampleRateProvider(SampleRateProvider *s)
{
	m_sampleRateProviders.append(s);
	updateXModeCombo();
}

void FFTPlotManagerSettings::removeSampleRateProvider(SampleRateProvider *s) { m_sampleRateProviders.removeAll(s); }

double FFTPlotManagerSettings::readSampleRate()
{
	double sr = 1;
	for(SampleRateProvider *ch : qAsConst(m_sampleRateProviders)) {
		if(ch->sampleRateAvailable()) {
			sr = ch->sampleRate();
			break;
		}
	}
	return sr;
}

void FFTPlotManagerSettings::updateXModeCombo()
{
	if(m_sampleRateAvailable) // already set
		return;
	m_sampleRateAvailable = true;
	if(m_sampleRateAvailable) {
		auto cb = m_xModeCb->combo();
		cb->insertItem(1, "Frequency", XMODE_TIME);
		QMetaObject::invokeMethod(cb, "setCurrentIndex", Qt::QueuedConnection, Q_ARG(int, 1));
	}
}

double FFTPlotManagerSettings::sampleRate() const { return m_samplingInfo.sampleRate; }

void FFTPlotManagerSettings::setSampleRate(double newSampleRate)
{
	if(qFuzzyCompare(m_samplingInfo.sampleRate, newSampleRate))
		return;
	m_samplingInfo.sampleRate = newSampleRate;
	Q_EMIT samplingInfoChanged(m_samplingInfo);
	updateXAxis();
}

uint32_t FFTPlotManagerSettings::bufferSize() const { return m_samplingInfo.bufferSize; }

void FFTPlotManagerSettings::setBufferSize(uint32_t newBufferSize)
{
	if(m_samplingInfo.bufferSize == newBufferSize)
		return;
	m_samplingInfo.plotSize = newBufferSize;
	m_samplingInfo.bufferSize = newBufferSize;
	Q_EMIT samplingInfoChanged(m_samplingInfo);
	updateXAxis();
}

double FFTPlotManagerSettings::freqOffset() const { return m_samplingInfo.freqOffset; }

void FFTPlotManagerSettings::setFreqOffset(double newFreqOffset)
{
	if(qFuzzyCompare(m_samplingInfo.freqOffset, newFreqOffset))
		return;
	m_samplingInfo.freqOffset = newFreqOffset;
	Q_EMIT samplingInfoChanged(m_samplingInfo);
	updateXAxis();
}

bool FFTPlotManagerSettings::complexMode() const { return m_samplingInfo.complexMode; }

void FFTPlotManagerSettings::setComplexMode(bool newComplexMode)
{
	if(m_samplingInfo.complexMode == newComplexMode)
		return;
	m_samplingInfo.complexMode = newComplexMode;
	Q_EMIT samplingInfoChanged(m_samplingInfo);
	updateXAxis();
}

void FFTPlotManagerSettings::setEnableAddRemovePlot(bool b) { m_addPlotBtn->setVisible(b); }

} // namespace adc
} // namespace scopy
