/*
 * Copyright (c) 2026 Analog Devices Inc.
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

#include "m2klogiccontroller.h"

#include "logicwidgets.h"
#include "m2klogicview.h"
#include "m2kattributeio.h"
#include "m2ksource.h"
#include "m2ktriggermath.h"
#include "sweepmath.h"

#include <core/acq_engine/acquisitionengine.h>
#include <core/acq_engine/datastore.h>
#include <core/acq_engine/samplebuffer.h>
#include <core/acq_ui/acqannotationchannel.h>
#include <core/acq_ui/acqaxis.h>
#include <core/acq_ui/acqdigitalchannel.h>
#include <core/acq_ui/acqinstrument.h>
#include <core/acq_ui/acqplot.h>
#include <core/acq_engine/externaldecoderprocessor.h>
#include <core/decoder/decodermanager.h>
#include <core/decoder/decoderpanel.h>

#include <gui/axishandle.h>
#include <gui/instrumenttemplate.h>
#include <gui/plot_utils.hpp>
#include <gui/plotaxis.h>
#include <gui/plotaxishandle.h>
#include <gui/plotnavigator.hpp>
#include <gui/plotwidget.h>
#include <gui/printplotmanager.h>
#include <gui/style.h>
#include <gui/widgets/cursorsettings.h>
#include <gui/widgets/menucollapsesection.h>
#include <gui/widgets/menucombo.h>
#include <gui/widgets/menucontrolbutton.h>
#include <gui/widgets/menulineedit.h>
#include <gui/widgets/menuonoffswitch.h>
#include <gui/widgets/menuspinbox.h>
#include <gui/widgets/plotinfo.h>
#include <gui/widgets/plotinfowidgets.h>
#include <gui/widgets/popupwidget.h>
#include <gui/widgets/toolbuttons.h>
#include <pluginbase/preferences.h>
#include <pluginbase/statusbarmanager.h>

#include <component/channel.h>
#include <component/device.h>

#include <QApplication>
#include <QColorDialog>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include <qwt_plot.h>
#include <qwt_scale_widget.h>

#include <algorithm>
#include <cmath>

using namespace scopy;
using namespace scopy::adalm2000;
using logicui::conditionCombo;
using scopy::acq::DataKey;

namespace {
const QString kGeneralGroup = QStringLiteral("General");
const QString kChannelsGroup = QStringLiteral("Channels");
const QString kDecodersGroup = QStringLiteral("Decoders");

constexpr int kFrameIntervalMs = 16;
constexpr int kMinSamples = 100;
constexpr int kMaxBuffer = 1 << 22;
constexpr int kMaxWindow = 1 << 26;
constexpr int kDelayMin = trigger::DELAY_MIN;
constexpr int kDelayMax = -trigger::DELAY_MIN - 1;
constexpr int kDelayApplyMs = 100;
constexpr int kTrigWaitMs = 250;
constexpr int kAutoTriggerMs = 1000;
constexpr double kMaxContinuousRate = 5e6;
constexpr double kMaxSampleRate = 100e6;

constexpr int kWarningIndentPx = 22;

constexpr int kSourceTriggerIn = 0;
constexpr int kSourceNone = 2;

gui::MenuSpinbox *samplesSpin(const QString &name, int value, int max, QWidget *parent)
{
	auto *s = new gui::MenuSpinbox(name, value, QStringLiteral("samples"), kMinSamples, max, true, false, true,
				       parent);
	s->setIncrementMode(gui::MenuSpinbox::IS_125);
	s->setCircleEnabled(true);
	return s;
}
} // namespace

M2kLogicController::M2kLogicController(ToolMenuEntry *tme, M2kContext *ctx, const QString &uri, QObject *parent)
	: M2kInstrumentController(tme, ctx, QStringLiteral("adalm2000-digital-in:") + uri, tr("Logic Analyzer"), parent)
{}

M2kLogicController::~M2kLogicController()
{
	AcqInstrumentController::stop();
	delete m_view;
}

void M2kLogicController::setupBlocks(scopy::component::Context *ctx)
{
	Q_UNUSED(ctx)
	InstrumentTemplate *it = m_ui->shell();
	it->addChannelGroup(kGeneralGroup);
	it->addChannelGroup(kChannelsGroup, true);
	it->addChannelGroup(kDecodersGroup, true);

	m_source = new M2kSource(m_ctx, QStringLiteral("logic"), m_ui->engine());
	m_ui->engine()->addSource(m_source);
	m_ui->setBufferSize(m_bufferSize);

	component::Device *dev = digital();
	m_source->set(dev, "sample_rate_in", logicui::rateValue(m_sampleRate), M2kSource::Reopen);
	m_source->set(dev, "trigger_streaming_flag", QStringLiteral("0"), M2kSource::Reopen);
	m_source->set(dev, "trigger_delay", QStringLiteral("0"));
	m_source->set(dev, "trigger_mode", trigger::toName(trigger::DIGITAL_MODE_OPTIONS, 0));
	for(int pin = 0; pin < CHANNELS; ++pin) {
		m_source->enableChannel(M2kSource::channelId(M2kSource::Digital, pin), true);
		m_source->set(m_source->channel(M2kSource::Digital, pin), "trigger_condition",
			      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS, trigger::DIGITAL_CONDITION_NONE));
	}
	if(hasExternalClock()) {
		m_source->set(dev, "clock_source", QStringLiteral("internal"), M2kSource::Reopen);
	}
	if(hasExternalTrigger()) {
		m_source->set(dev, "trigger_source", trigger::toName(trigger::DIGITAL_SOURCE_OPTIONS, kSourceNone));
		m_source->set(dev, "trigger_external_condition",
			      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS, trigger::DIGITAL_CONDITION_NONE));
	}
}

component::Device *M2kLogicController::digital() const { return m_source->device(M2kSource::Digital); }

bool M2kLogicController::hasExternalTrigger() const { return attr::find(digital(), "trigger_source") != nullptr; }

bool M2kLogicController::hasExternalClock() const { return attr::find(digital(), "clock_source") != nullptr; }

void M2kLogicController::setupPlots()
{
	setupCenter();
	m_view->setupPins(kChannelsGroup);
	setupTopRail();

	InstrumentTemplate *it = m_ui->shell();
	MenuSectionCollapseWidget *group = it->addChannelGroup(kGeneralGroup);
	MenuControlButton *general =
		it->addChannelRow(group, tr("General settings"), QColor(), QStringLiteral("general"));
	general->checkBox()->setVisible(false);
	it->addMenuPage(QStringLiteral("general"), buildGeneralPage());
	MenuControlButton *trig = it->addChannelRow(group, tr("Trigger"), QColor(), QStringLiteral("trigger"));
	m_trigEnable = trig->checkBox();
	m_trigEnable->setChecked(true);
	m_trigStatus = addRowStatus(trig);
	m_trigWaitTimer = new QTimer(this);
	m_trigWaitTimer->setSingleShot(true);
	connect(m_trigWaitTimer, &QTimer::timeout, this, [this]() { setTriggerStatus(tr("Waiting")); });
	setTriggerStatus(tr("Stop"));
	it->addMenuPage(QStringLiteral("trigger"), buildTriggerPage());
	addHoverButton(tr("Cursors"), m_view->buildCursorsPage());

	connect(m_ui, &scopy::adc::AcqInstrument::started, this, &M2kLogicController::onStarted);
	connect(m_ui, &scopy::adc::AcqInstrument::cycleComplete, this, &M2kLogicController::onCycleComplete);
	connect(m_ui, &scopy::adc::AcqInstrument::stopped, this, &M2kLogicController::onStopped);
	connect(m_source, &M2kSource::sampleRateChanged, this, [this](int input, double hz) {
		if(input != M2kSource::Digital) {
			return;
		}
		m_sampleRate = hz;
		m_rateSpin->setValueSilent(hz);
		applyXTransform();
	});

	setupCalibrationGate();
	applySweep();
	m_view->layoutTracks();
	general->click();
}

void M2kLogicController::setupDecoders()
{
	createDecoders();
	m_view->setupDecoders(decoders(), kDecodersGroup, m_plotWindow);
}

void M2kLogicController::setupCenter()
{
	m_view = new M2kLogicView(m_source, m_ui, tr("Logic Analyzer"), this);
	m_plot = m_view->plot();
	m_ui->shell()->setCenterWidget(m_view->widget());
	PlotWidget *pw = m_plot->plot();
	PlotAxis *x = m_view->xAxis();
	m_continuityWarning = pw->getPlotInfo()->addLabelInfo(IP_LEFT, IP_BOTTOM);
	m_continuityWarning->setText(tr("Data might not be continuous, lower the sample rate or the plot window"));
	Style::setStyle(m_continuityWarning, style::properties::label::warning);
	m_continuityWarning->setIndent(kWarningIndentPx);

	m_trigHandle = new PlotAxisHandle(pw, x);
	m_trigHandle->handle()->setColor(Style::getColor(json::theme::interactive_primary_idle));
	m_trigHandle->handle()->setBounded(false);
	pw->addPlotAxisHandle(m_trigHandle);
	m_delayTimer = new QTimer(this);
	m_delayTimer->setSingleShot(true);
	m_delayTimer->setInterval(kDelayApplyMs);
	connect(m_trigHandle, &PlotAxisHandle::scalePosChanged, this, [this](double pos) {
		const int target = std::clamp(qRound(m_dragDelay - pos * m_sampleRate), delayMin(), kDelayMax);
		shiftToDelay(target);
		m_trigHandle->setPositionSilent(0.0);
		QMetaObject::invokeMethod(
			m_trigHandle, [this]() { m_trigHandle->setPositionSilent(0.0); }, Qt::QueuedConnection);
		m_delaySpin->setValueSilent(m_dragDelay);
		m_plot->replot();
		if(!m_delayTimer->isActive()) {
			m_delayTimer->start();
		}
	});
	connect(m_delayTimer, &QTimer::timeout, this, [this]() { setDelay(m_dragDelay); });

	m_frameTimer = new QTimer(this);
	m_frameTimer->setInterval(kFrameIntervalMs);
	connect(m_frameTimer, &QTimer::timeout, this, [this]() {
		if(m_dirty) {
			m_dirty = false;
			m_plot->replot();
		}
	});
}

void M2kLogicController::setupTopRail()
{
	InstrumentTemplate *it = m_ui->shell();
	connect(it->infoBtn(), &QAbstractButton::clicked, this, []() {
		QDesktopServices::openUrl(QUrl(
			QStringLiteral("https://analogdevicesinc.github.io/scopy/plugins/m2k/logic_analyzer.html")));
	});
	auto *printManager = new PrintPlotManager(this);
	connect(it->printBtn(), &QAbstractButton::clicked, this, [this, printManager]() {
		printManager->printPlots({m_plot->plot()}, QStringLiteral("Logic Analyzer"));
	});
	connect(it->exportBtn(), &QAbstractButton::clicked, this, &M2kLogicController::exportFile);
}

QWidget *M2kLogicController::buildGeneralPage()
{
	MenuSectionCollapseWidget *section = m_ui->shell()->createMenuSection(tr("SWEEP"), SO_DEV);
	m_rateSpin = new gui::MenuSpinbox(tr("Sample Rate"), m_sampleRate, QStringLiteral("Hz"), 1, kMaxSampleRate,
					  true, false, true, section);
	m_rateSpin->setIncrementMode(gui::MenuSpinbox::IS_125);
	m_rateSpin->setCircleEnabled(true);
	m_bufferSpin = samplesSpin(tr("Buffer Size"), m_bufferSize, kMaxBuffer, section);
	m_windowSwitch = new MenuOnOffSwitch(tr("Custom plot window"), section, false);
	m_windowSwitch->setToolTip(tr("Off: the plot window follows the buffer size. On: a wider plot window "
				      "streams consecutive buffers."));
	m_windowSpin = samplesSpin(tr("Plot Window"), m_plotWindow, kMaxWindow, section);
	m_windowSpin->setEnabled(false);
	m_delaySpin = new gui::MenuSpinbox(tr("Delay"), m_delay, QStringLiteral("samples"), delayMin(), kDelayMax, true,
					   false, true, section);
	m_delaySpin->setIncrementMode(gui::MenuSpinbox::IS_FIXED);
	m_delaySpin->setCircleEnabled(true);
	auto *hint = new QLabel(tr("A plot window wider than the buffer streams: it triggers once, then joins "
				   "consecutive buffers. The delay applies to triggered buffers only."),
				section);
	hint->setWordWrap(true);
	Style::setStyle(hint, style::properties::label::subtle);

	section->add(m_rateSpin);
	section->add(m_bufferSpin);
	section->add(m_windowSwitch);
	section->add(m_windowSpin);
	m_clockSwitch = new MenuOnOffSwitch(tr("External clock (DIO0)"), section, false);
	if(!hasExternalClock()) {
		m_clockSwitch->setEnabled(false);
		m_clockSwitch->setToolTip(tr("The firmware does not support an external clock."));
	} else {
		m_clockSwitch->setToolTip(tr("Samples on the edges of DIO0. Without a clock on DIO0 the logic analyzer "
					     "stops until DIO0 toggles or the M2K is replugged."));
	}
	section->add(m_delaySpin);
	section->add(m_clockSwitch);
	m_clockSwitch->setVisible(false);
	section->add(hint);

	connect(m_rateSpin, &gui::MenuSpinbox::valueChanged, this, &M2kLogicController::setSampleRate);
	connect(m_bufferSpin, &gui::MenuSpinbox::valueChanged, this,
		[this](double v) { setBufferSize(static_cast<int>(v)); });
	connect(m_windowSwitch->onOffswitch(), &QAbstractButton::toggled, this, &M2kLogicController::setCustomWindow);
	connect(m_windowSpin, &gui::MenuSpinbox::valueChanged, this,
		[this](double v) { setPlotWindow(static_cast<int>(v)); });
	connect(m_delaySpin, &gui::MenuSpinbox::valueChanged, this, [this](double v) { setDelay(qRound(v)); });
	connect(m_clockSwitch->onOffswitch(), &QAbstractButton::toggled, this, [this](bool on) {
		if(!on) {
			setExternalClock(false);
			return;
		}
		QSignalBlocker block(m_clockSwitch->onOffswitch());
		m_clockSwitch->onOffswitch()->setChecked(false);
		confirmExternalClock();
	});

	MenuSectionCollapseWidget *view = m_view->createViewSection();

	return page({section, view});
}

QWidget *M2kLogicController::buildTriggerPage()
{
	InstrumentTemplate *it = m_ui->shell();
	MenuSectionCollapseWidget *logic = it->createMenuSection(tr("TRIGGER"), SO_DEV);
	m_autoCombo = new MenuCombo(tr("Mode"), logic);
	m_autoCombo->combo()->addItems({tr("Normal"), tr("Auto")});
	logic->add(m_autoCombo);
	connect(m_autoCombo->combo(), &QComboBox::currentIndexChanged, this, &M2kLogicController::applyAutoTrigger);
	m_view->addTriggerControls(logic);

	MenuSectionCollapseWidget *ext = it->createMenuSection(tr("EXTERNAL TRIGGER"), SO_DEV);
	m_extSwitch = new MenuOnOffSwitch(tr("Enable"), ext, false);
	m_extConditionCombo = conditionCombo(tr("Condition"), ext);
	ext->add(m_extSwitch);
	ext->add(m_extConditionCombo);
	if(!hasExternalTrigger()) {
		auto *warning = new QLabel(tr("The firmware does not support external triggering."), ext);
		warning->setWordWrap(true);
		Style::setStyle(warning, style::properties::label::subtle);
		ext->add(warning);
		m_extSwitch->setEnabled(false);
	}

	auto applyExternal = [this]() {
		if(!hasExternalTrigger()) {
			return;
		}
		const bool on = m_extSwitch->onOffswitch()->isChecked();
		m_extConditionCombo->setEnabled(on);
		const bool armed = on && m_trigEnable->isChecked();
		const int condition =
			armed ? m_extConditionCombo->combo()->currentData().toInt() : trigger::DIGITAL_CONDITION_NONE;
		m_source->set(digital(), "trigger_source",
			      trigger::toName(trigger::DIGITAL_SOURCE_OPTIONS, armed ? kSourceTriggerIn : kSourceNone),
			      M2kSource::Restart);
		m_source->set(digital(), "trigger_external_condition",
			      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS, condition), M2kSource::Restart);
	};
	connect(m_extSwitch->onOffswitch(), &QAbstractButton::toggled, this, applyExternal);
	connect(m_trigEnable, &QAbstractButton::toggled, this, [this, applyExternal]() {
		setTriggerStatus(m_ui->engine()->isRunning() ? tr("Waiting") : tr("Stop"));
		m_view->setArmed(m_trigEnable->isChecked());
		applyExternal();
		applyAutoTrigger();
		applyXTransform();
	});
	connect(m_extConditionCombo->combo(), &QComboBox::currentIndexChanged, this, applyExternal);
	m_extConditionCombo->setEnabled(false);
	applyAutoTrigger();
	return page({logic, ext});
}

void M2kLogicController::applyAutoTrigger()
{
	const QString none = trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS, trigger::DIGITAL_CONDITION_NONE);
	QList<M2kSource::Setting> untriggered;
	for(int pin = 0; pin < CHANNELS; ++pin) {
		untriggered.append({m_source->channel(M2kSource::Digital, pin), "trigger_condition", none});
	}
	if(hasExternalTrigger()) {
		untriggered.append(
			{digital(), "trigger_source", trigger::toName(trigger::DIGITAL_SOURCE_OPTIONS, kSourceNone)});
		untriggered.append({digital(), "trigger_external_condition", none});
	}
	const bool on = m_autoCombo->combo()->currentIndex() == 1 && m_trigEnable->isChecked();
	m_source->setAutoTrigger(M2kSource::Digital, on ? kAutoTriggerMs : 0, untriggered);
}

void M2kLogicController::onStarted()
{
	m_view->onStarted();
	m_frameTimer->start();
	setTriggerStatus(tr("Waiting"));
	refreshPlotInfo();
}

void M2kLogicController::onCycleComplete()
{
	if(m_ui->engine()->isRunning()) {
		setTriggerStatus(m_source->lastTimedOut(M2kSource::Digital) ? tr("Auto") : tr("Triggered"));
		const double bufferMs = 1000.0 * m_bufferSize / m_sampleRate;
		m_trigWaitTimer->start(kTrigWaitMs + static_cast<int>(bufferMs));
	}
	const bool delayChanged = m_source->bufferDelay(M2kSource::Digital) != m_shownDelay;
	if(delayChanged) {
		m_shownDelay = m_source->bufferDelay(M2kSource::Digital);
		applyXTransform();
	}
	m_view->pull();
	if(delayChanged && !isStreaming()) {
		const int pending = m_dragDelay;
		m_dragDelay = m_shownDelay;
		shiftToDelay(pending);
	}
	m_dirty = true;
}

void M2kLogicController::onStopped()
{
	m_frameTimer->stop();
	onCycleComplete();
	m_view->onStopped();
	m_trigWaitTimer->stop();
	setTriggerStatus(tr("Stop"));
	refreshPlotInfo();
	m_plot->replot();
}

void M2kLogicController::single()
{
	m_ui->single(static_cast<unsigned int>((m_plotWindow + m_bufferSize - 1) / m_bufferSize));
}

void M2kLogicController::setSampleRate(double hz)
{
	hz = std::clamp(hz, 1.0, kMaxSampleRate);
	restartIfRunning([this, hz]() {
		m_sampleRate = hz;
		m_source->set(digital(), "sample_rate_in", logicui::rateValue(hz), M2kSource::Reopen);
		applyXTransform();
	});
}

void M2kLogicController::setBufferSize(int n)
{
	n = std::clamp(n, kMinSamples, kMaxBuffer);
	restartIfRunning([this, n]() {
		const bool streaming = isStreaming();
		m_bufferSize = n;
		m_ui->setBufferSize(n);
		m_plotWindow = streaming ? std::max(m_plotWindow, n) : n;
		applySweep();
	});
}

void M2kLogicController::setPlotWindow(int n)
{
	n = isCustomWindow() ? std::clamp(n, m_bufferSize, kMaxWindow) : m_bufferSize;
	restartIfRunning([this, n]() {
		m_plotWindow = n;
		applySweep();
	});
}

bool M2kLogicController::isCustomWindow() const { return m_windowSwitch->onOffswitch()->isChecked(); }

void M2kLogicController::setCustomWindow(bool on)
{
	QSignalBlocker block(m_windowSwitch->onOffswitch());
	m_windowSwitch->onOffswitch()->setChecked(on);
	m_windowSpin->setEnabled(on);
	if(!on && m_plotWindow != m_bufferSize) {
		setPlotWindow(m_bufferSize);
	}
}

void M2kLogicController::setDelay(int samples)
{
	m_delay = std::clamp(samples, delayMin(), kDelayMax);
	m_dragDelay = m_delay;
	m_delaySpin->setValueSilent(m_delay);
	m_source->set(digital(), "trigger_delay", QString::number(isStreaming() ? 0 : m_delay), M2kSource::Restart);
}

void M2kLogicController::shiftToDelay(int samples)
{
	PlotAxis *x = m_view->xAxis();
	const double shift = (samples - m_dragDelay) / m_sampleRate;
	m_dragDelay = samples;
	x->setInterval(x->min() + shift, x->max() + shift);
}

void M2kLogicController::setExternalClock(bool on)
{
	QSignalBlocker block(m_clockSwitch->onOffswitch());
	m_clockSwitch->onOffswitch()->setChecked(on);
	m_source->set(digital(), "clock_source", on ? QStringLiteral("external") : QStringLiteral("internal"),
		      M2kSource::Reopen);
}

void M2kLogicController::confirmExternalClock()
{
	auto *popup = new PopupWidget(QApplication::activeWindow());
	popup->setTitle(tr("Enable the external clock?"));
	popup->setDescription(
		tr("The logic analyzer will sample on the edges of DIO0, so connect the clock first.\n\n"
		   "**Warning:** if DIO0 has no clock, the logic analyzer stops. It stays stopped even after "
		   "switching back to the internal clock, until DIO0 toggles or the M2K is replugged."));
	popup->getContinueBtn()->setText(tr("Enable"));
	popup->getExitBtn()->setText(tr("Cancel"));
	popup->setFocusOnExitButton();
	popup->enableTintedOverlay(true);
	popup->enableCenterOnParent(true);
	Style::setBackgroundColor(popup, json::theme::background_primary);
	connect(popup->getContinueBtn(), &QPushButton::clicked, this, [this, popup]() {
		setExternalClock(true);
		popup->deleteLater();
	});
	connect(popup->getExitBtn(), &QPushButton::clicked, popup, &QObject::deleteLater);
}

int M2kLogicController::delayMin() const { return std::max(kDelayMin, -m_bufferSize); }

double M2kLogicController::timeOffset() const { return isStreaming() ? 0.0 : m_shownDelay / m_sampleRate; }

void M2kLogicController::applySweep()
{
	m_delaySpin->setMinValue(delayMin());
	setDelay(m_delay);
	m_shownDelay = 0;
	const bool streaming = isStreaming();
	m_source->set(digital(), "trigger_streaming_flag", streaming ? QStringLiteral("1") : QStringLiteral("0"),
		      M2kSource::Reopen);
	m_source->setKernelBuffers(M2kSource::Digital, sweep::kernelBuffers(m_plotWindow, m_bufferSize));
	m_bufferSpin->setValueSilent(m_bufferSize);
	m_windowSpin->setValueSilent(m_plotWindow);
	m_delaySpin->setEnabled(!streaming);
	m_view->setDepth(m_plotWindow);
	applyXTransform();
}

void M2kLogicController::applyXTransform()
{
	const double sr = m_sampleRate;
	const bool streaming = isStreaming();
	const double offset = timeOffset();
	m_view->setTiming(sr, m_plotWindow, offset);
	m_trigHandle->handle()->setVisible(!streaming && m_trigEnable->isChecked());
	m_trigHandle->setPositionSilent(0.0);
	m_continuityWarning->setVisible(streaming && sr > kMaxContinuousRate);
	refreshPlotInfo();
	if(!m_ui->engine()->isRunning()) {
		onCycleComplete();
	}
	m_plot->replot();
}

void M2kLogicController::setTriggerStatus(const QString &status)
{
	m_trigStatus->setText(m_trigEnable->isChecked() ? status : tr("Disabled"));
}

void M2kLogicController::refreshPlotInfo()
{
	m_plot->setAcqInfo(m_plotWindow, m_sampleRate, m_ui->engine()->isRunning());
}

void M2kLogicController::setChannelEnabled(int pin, bool on) { m_view->setPinEnabled(pin, on); }

bool M2kLogicController::isChannelEnabled(int pin) const { return m_view->isPinEnabled(pin); }

void M2kLogicController::setChannelName(int pin, const QString &name) { m_view->setPinName(pin, name); }

QString M2kLogicController::channelName(int pin) const { return m_view->pinName(pin); }

void M2kLogicController::setChannelColor(int pin, const QColor &color) { m_view->setPinColor(pin, color); }

QColor M2kLogicController::channelColor(int pin) const { return m_view->pinColor(pin); }

void M2kLogicController::setShowSamples(bool on) { m_view->setShowSamples(on); }

bool M2kLogicController::showSamples() const { return m_view->showSamples(); }

void M2kLogicController::setTraceHeight(int pin, int px) { m_view->setTraceHeight(pin, px); }

int M2kLogicController::traceHeight(int pin) const { return m_view->traceHeight(pin); }

void M2kLogicController::setTriggerCondition(int pin, int index) { m_view->setCondition(pin, index); }

int M2kLogicController::triggerCondition(int pin) const { return m_view->condition(pin); }

bool M2kLogicController::canRun() const { return m_view->hasPins(); }

void M2kLogicController::exportFile() { m_view->exportDialog(m_ui, tr("Logic Analyzer")); }

bool M2kLogicController::exportData(const QString &path) const { return m_view->exportData(path); }

bool M2kLogicController::exportAnnotations(const QString &path) const { return m_view->exportAnnotations(path); }

#include "moc_m2klogiccontroller.cpp"
