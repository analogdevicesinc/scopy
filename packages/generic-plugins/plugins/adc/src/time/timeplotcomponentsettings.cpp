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

#include <timeplotcomponentsettings.h>
#include <gui/widgets/menusectionwidget.h>
#include <gui/widgets/menucollapsesection.h>
#include <gui/widgets/plotlegend.h>
#include <QWidget>
#include <QLineEdit>
#include <timeplotcomponentchannel.h>
#include <style.h>
#include <pluginbase/preferences.h>
#include <filemanager.h>

using namespace scopy;
using namespace scopy::adc;

TimePlotComponentSettings::TimePlotComponentSettings(TimePlotComponent *plt, QWidget *parent)
	: QWidget(parent)
	, ToolComponent()
	, m_plotComponent(plt)
	, m_autoscaleEnabled(false)
	, m_running(false)

{
	// This could be refactored in it's own class
	QVBoxLayout *v = new QVBoxLayout(this);
	v->setSpacing(0);
	v->setMargin(0);
	setLayout(v);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

	MenuSectionCollapseWidget *plotMenu = new MenuSectionCollapseWidget(
		"SETTINGS", MenuCollapseSection::MHCW_NONE, MenuCollapseSection::MHW_BASEWIDGET, parent);

	QLabel *plotTitleLabel = new QLabel("Plot title");
	Style::setStyle(plotTitleLabel, style::properties::label::menuSmall);

	m_plotTitle = new QLineEdit(m_plotComponent->name());
	Style::setStyle(m_plotTitle, style::properties::lineedit::menuLineEdit);
	connect(m_plotTitle, &QLineEdit::textChanged, this, [=](QString s) {
		m_plotComponent->setName(s);
		//	plotMenu->setTitle("PLOT - " + s);
	});

	m_labelsSwitch = new MenuOnOffSwitch("Show plot labels", plotMenu, false);
	connect(m_labelsSwitch->onOffswitch(), &QAbstractButton::toggled, m_plotComponent,
		&PlotComponent::showPlotLabels);

	m_legendSwitch = new MenuOnOffSwitch("Show legend", plotMenu, false);
	connect(m_legendSwitch->onOffswitch(), &QAbstractButton::toggled, m_plotComponent->legend(),
		&PlotLegend::setVisible);

	m_yCtrl = new MenuPlotAxisRangeControl(m_plotComponent->timePlot()->yAxis(), this);

	m_autoscaleBtn = new MenuOnOffSwitch(tr("AUTOSCALE"), plotMenu, false);

	m_autoscaler = new PlotAutoscaler(this);
	connect(m_autoscaler, &PlotAutoscaler::newMin, m_yCtrl, &MenuPlotAxisRangeControl::setMin);
	connect(m_autoscaler, &PlotAutoscaler::newMax, m_yCtrl, &MenuPlotAxisRangeControl::setMax);

	connect(m_yCtrl, &MenuPlotAxisRangeControl::intervalChanged, this, [=](double min, double max) {
		bool singleYMode = false;
		if(m_plotComponent->XYXChannel()) {
			singleYMode = dynamic_cast<TimePlotComponentChannel *>(
					      m_plotComponent->XYXChannel()->plotChannelCmpt())
					      ->m_singleYMode;
		}

		if(singleYMode) {
			m_plotComponent->xyPlot()->xAxis()->setInterval(m_yCtrl->min(), m_yCtrl->max());
		}
		m_plotComponent->xyPlot()->yAxis()->setInterval(m_yCtrl->min(), m_yCtrl->max());
	});

	connect(m_autoscaleBtn->onOffswitch(), &QAbstractButton::toggled, this, [=](bool b) {
		m_yCtrl->setEnabled(!b);
		m_autoscaleEnabled = b;
		toggleAutoScale();
	});

	MenuSectionCollapseWidget *yaxis = new MenuSectionCollapseWidget("Y-AXIS", MenuCollapseSection::MHCW_NONE,
									 MenuCollapseSection::MHW_BASEWIDGET, parent);

	MenuSectionCollapseWidget *xySection = new MenuSectionCollapseWidget(
		"XY PLOT", MenuCollapseSection::MHCW_ONOFF, MenuCollapseSection::MHW_BASEWIDGET, parent);
	QAbstractButton *xySwitch = xySection->collapseSection()->header();

	m_xAxisSrc = new MenuCombo("XY - X Axis source");
	InfoIconWidget::addHoveringInfoToWidget(
		m_xAxisSrc->label(), "Selects which channel provides the X-axis values for the XY plot", m_xAxisSrc);
	connect(m_xAxisSrc->combo(), qOverload<int>(&QComboBox::currentIndexChanged), this, [=](int idx) {
		QComboBox *cb = m_xAxisSrc->combo();
		ChannelComponent *c = static_cast<ChannelComponent *>(cb->itemData(idx).value<void *>());
		m_plotComponent->setXYXChannel(c);
	});

	m_xAxisShow = new MenuOnOffSwitch("XY - Plot X source", plotMenu, false);
	InfoIconWidget::addHoveringInfoToWidget(
		m_xAxisShow->label(), "Plots selected channel by itself over the current XY plot", m_xAxisShow);
	connect(xySwitch, &QAbstractButton::toggled, this, [=](bool b) {
		m_plotComponent->xyDockWidget()->setActivated(b);
		m_xAxisSrc->setVisible(b);
		m_xAxisShow->setVisible(b);
	});

	connect(m_xAxisShow->onOffswitch(), &QAbstractButton::toggled, this,
		[=](bool b) { m_plotComponent->showXSourceOnXy(b); });

	m_yModeCb = new MenuCombo("YMODE", plotMenu);
	InfoIconWidget::addHoveringInfoToWidget(m_yModeCb->label(),
						"Set Y axis scaling mode\nThis does not affect the data", m_yModeCb);
	auto ycb = m_yModeCb->combo();
	ycb->addItem("ADC Counts", YMODE_COUNT);
	ycb->addItem("% Full Scale", YMODE_FS);

	connect(ycb, qOverload<int>(&QComboBox::currentIndexChanged), this,
		[=](int idx) { applyYMode(static_cast<YMode>(ycb->itemData(idx).toInt())); });

	m_deletePlot = new QPushButton("Delete Plot");
	StyleHelper::BasicButton(m_deletePlot);
	connect(m_deletePlot, &QAbstractButton::clicked, this, [=]() { Q_EMIT requestDeletePlot(); });

	QPushButton *exportBtn = new QPushButton("Export plot to CSV");
	StyleHelper::BasicButton(exportBtn);
	connect(exportBtn, &QPushButton::clicked, this, [=]() {
		QString csvData = m_plotComponent->timePlot()->generateCsvData();
		FileManagerHelper::saveDataToFile(this, csvData, tr("Export Plot Data"));
	});

	yaxis->contentLayout()->setSpacing(2);
	yaxis->contentLayout()->addWidget(m_autoscaleBtn);
	yaxis->contentLayout()->addWidget(m_yCtrl);
	yaxis->contentLayout()->addWidget(m_yModeCb);

	plotMenu->contentLayout()->addWidget(plotTitleLabel);
	plotMenu->contentLayout()->addWidget(m_plotTitle);
	plotMenu->contentLayout()->addWidget(m_labelsSwitch);
	plotMenu->contentLayout()->addWidget(m_legendSwitch);
	plotMenu->contentLayout()->addWidget(exportBtn);
	plotMenu->contentLayout()->setSpacing(10);

	xySection->add(m_xAxisSrc);
	xySection->add(m_xAxisShow);

	v->setSpacing(10);
	v->addWidget(yaxis);
	v->addWidget(xySection);
	v->addWidget(plotMenu);
	v->addWidget(m_deletePlot);
	v->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Expanding));

	m_autoscaleBtn->setVisible(true);
	m_yCtrl->setVisible(true);
	m_xAxisSrc->setVisible(false);
	m_xAxisShow->setVisible(false);

	// init
	xySwitch->setChecked(false);
	m_yCtrl->setMin(-2048);
	m_yCtrl->setMax(2048);
	m_labelsSwitch->onOffswitch()->setChecked(Preferences::get("adc_plot_labels").toBool());

	m_deletePlotHover = new QPushButton("", nullptr);
	m_deletePlotHover->setMaximumSize(16, 16);
	m_deletePlotHover->setIcon(QIcon(":/gui/icons/orange_close.svg"));

	connect(m_deletePlotHover, &QAbstractButton::clicked, this, [=]() { Q_EMIT requestDeletePlot(); });

	m_settingsPlotHover = new QPushButton("", nullptr);
	m_settingsPlotHover->setMaximumSize(16, 16);
	m_settingsPlotHover->setIcon(
		QIcon(":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) + "/icons/preferences.svg"));

	connect(m_settingsPlotHover, &QAbstractButton::clicked, this, [=]() { Q_EMIT requestSettings(); });

	m_plotComponent->timePlot()->plotButtonManager()->add(m_deletePlotHover);
	m_plotComponent->timePlot()->plotButtonManager()->add(m_settingsPlotHover);
	m_autoscaleBtn->onOffswitch()->setChecked(true);

	// setCurrentIndex() emits nothing when the combo is already there, and it starts on
	// index 0 - so go through setYMode(), which applies regardless.
	auto y = Preferences::get("adc_default_y_mode").toInt();
	int idx = qBound(0, y, m_yModeCb->combo()->count() - 1);
	setYMode(static_cast<YMode>(m_yModeCb->combo()->itemData(idx).toInt()));
}

void TimePlotComponentSettings::showDeleteButtons(bool b)
{
	m_deletePlotHover->setVisible(b);
	m_deletePlot->setVisible(b);
}

void TimePlotComponentSettings::showPlotButtons(bool b)
{
	m_plotComponent->timePlot()->plotButtonManager()->setVisible(b);
	m_deletePlot->setVisible(b);
	m_settingsPlotHover->setVisible(b);
	m_deletePlotHover->setVisible(b);
}

TimePlotComponentSettings::~TimePlotComponentSettings() {}

void TimePlotComponentSettings::addChannel(ChannelComponent *c)
{
	// https://stackoverflow.com/questions/44501171/qvariant-with-custom-class-pointer-does-not-return-same-address

	auto timePlotComponentChannel = dynamic_cast<TimePlotComponentChannel *>(c->plotChannelCmpt());
	m_xAxisSrc->combo()->addItem(c->name(), QVariant::fromValue(static_cast<void *>(c)));
	m_autoscaler->addChannels(timePlotComponentChannel->m_timePlotCh);
	ScaleProvider *sp = dynamic_cast<ScaleProvider *>(c);
	if(sp) {
		m_scaleProviders.append(sp);
		updateYModeCombo();
		if(m_yModeCb->combo()->findData(m_ymode) >= 0) {
			sp->setYMode(m_ymode);
		}
	}

	// Handle channel name changes
	connect(c, &ChannelComponent::nameChanged, this, [this, c](const QString &name) {
		int idx = m_xAxisSrc->combo()->findData(QVariant::fromValue(static_cast<void *>(c)));
		if(idx >= 0) {
			m_xAxisSrc->combo()->setItemText(idx, name);
		}
	});

	m_channels.append(c);
}

void TimePlotComponentSettings::removeChannel(ChannelComponent *c)
{
	m_channels.removeAll(c);
	disconnect(c, &ChannelComponent::nameChanged, this, nullptr);
	int comboId = m_xAxisSrc->combo()->findData(QVariant::fromValue(static_cast<void *>(c)));
	m_xAxisSrc->combo()->removeItem(comboId);

	TimePlotComponentChannel *chcmpt = dynamic_cast<TimePlotComponentChannel *>(c->plotChannelCmpt());

	m_autoscaler->removeChannels(chcmpt->m_timePlotCh);
	ScaleProvider *sp = dynamic_cast<ScaleProvider *>(c);
	if(sp) {
		m_scaleProviders.removeAll(sp);
		updateYModeCombo();
	}
}

void TimePlotComponentSettings::onInit() {}

void TimePlotComponentSettings::onDeinit() {}

void TimePlotComponentSettings::onStart()
{
	m_running = true;
	toggleAutoScale();
}

void TimePlotComponentSettings::onStop()
{
	m_running = false;
	toggleAutoScale();
}

void TimePlotComponentSettings::toggleAutoScale()
{
	if(m_running && m_autoscaleEnabled) {
		m_autoscaler->start();
	} else {
		m_autoscaler->stop();
	}
}

YMode TimePlotComponentSettings::yMode() const { return m_ymode; }

bool TimePlotComponentSettings::setYMode(YMode mode)
{
	QComboBox *cb = m_yModeCb->combo();
	int idx = cb->findData(mode);
	if(idx < 0) {
		return false;
	}
	// Keep the combo in sync without relying on its signal to do the work: when it is
	// already on idx there is no signal, and applyYMode() must still run.
	QSignalBlocker blocker(cb);
	cb->setCurrentIndex(idx);
	blocker.unblock();
	applyYMode(mode);
	return true;
}

void TimePlotComponentSettings::applyYMode(YMode mode)
{
	m_ymode = mode;
	for(ScaleProvider *c : qAsConst(m_scaleProviders)) {
		c->setYMode(mode);
	}
	updateYAxis();
}

void TimePlotComponentSettings::updateYModeCombo()
{
	bool scaleItemCbtmp = true;
	for(ScaleProvider *s : qAsConst(m_scaleProviders)) {
		if(s->scaleAvailable() == false) {
			scaleItemCbtmp = false;
			break;
		}
	}

	int idx = m_yModeCb->combo()->findData(YMODE_SCALE);
	if(scaleItemCbtmp) {
		// need scale item
		if(idx == -1) {
			m_yModeCb->combo()->addItem("Scale", YMODE_SCALE);
		}

	} else {
		// no need -- findData() returns -1 when absent, which removeItem() must not see
		if(idx != -1) {
			m_yModeCb->combo()->removeItem(idx);
		}
	}
}

void TimePlotComponentSettings::updateYAxis()
{
	// The fold below starts from inverted sentinels, so with no channels yet it would
	// push min > max into the range control. Leave the range alone in that case.
	if(!m_scaleProviders.isEmpty()) {
		double max = -1000000.0;
		double min = 1000000.0;
		for(ScaleProvider *s : qAsConst(m_scaleProviders)) {
			if(s->yMax() > max) {
				max = s->yMax();
			}
			if(s->yMin() < min) {
				min = s->yMin();
			}
		}
		m_yCtrl->setMin(min);
		m_yCtrl->setMax(max);
	}

	auto timePlotYAxis = m_plotComponent->timePlot()->yAxis();
	switch(m_ymode) {
	case YMODE_COUNT:
		// Move this to iio_units function
		timePlotYAxis->setUnits("counts");
		timePlotYAxis->scaleDraw()->setFloatPrecision(3);
		timePlotYAxis->getFormatter()->setTwoDecimalMode(false);
		break;
	case YMODE_FS:
		timePlotYAxis->setUnits("");
		timePlotYAxis->scaleDraw()->setFloatPrecision(3);
		timePlotYAxis->getFormatter()->setTwoDecimalMode(false);
		break;
	case YMODE_SCALE:
		if(!m_scaleProviders.isEmpty()) {
			timePlotYAxis->setUnits(m_scaleProviders[0]->unit().symbol);
		}
		timePlotYAxis->scaleDraw()->setFloatPrecision(3);
		timePlotYAxis->getFormatter()->setTwoDecimalMode(true);
		break;
	default:
		break;
	}

	timePlotYAxis->scaleDraw()->invalidateCache();
	timePlotYAxis->updateAxisScale();
}
