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

#include "m2kattributeio.h"
#include "m2ksource.h"
#include "m2ktriggermath.h"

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
#include <QVBoxLayout>

#include <qwt_plot.h>
#include <qwt_scale_widget.h>

#include <algorithm>
#include <cmath>

using namespace scopy;
using namespace scopy::adalm2000;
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
constexpr int kMinKernelBuffers = 4;
constexpr int kMaxKernelBuffers = 64;
constexpr qint64 kMaxKernelSamples = qint64(kMaxKernelBuffers) * (1 << 21);

constexpr int kTopPx = 8;
constexpr int kInfoSpacingPx = 6;
constexpr int kWarningIndentPx = 22;
constexpr int kTrackGapPx = 2;
constexpr int kMinTracePx = 10;
constexpr int kMaxTracePx = 100;
constexpr int kDecodeRowPx = 24;
constexpr int kDecodeGapPx = 6;

const QList<QPair<QString, int>> kConditions = {
	{QStringLiteral("-"), trigger::DIGITAL_CONDITION_NONE},
	{QStringLiteral("Rising edge"), 0},
	{QStringLiteral("Falling edge"), 1},
	{QStringLiteral("Low"), 2},
	{QStringLiteral("High"), 3},
	{QStringLiteral("Any edge"), 4},
};

constexpr int kSourceTriggerIn = 0;
constexpr int kSourceAnalogIn = 1;
constexpr int kSourceNone = 2;

QString rateValue(double hz) { return QString::number(hz + 1, 'g', 12); }

QString csvField(QString text) { return QLatin1Char('"') + text.replace('"', QStringLiteral("\"\"")) + '"'; }

MenuCombo *conditionCombo(const QString &label, QWidget *parent)
{
	auto *combo = new MenuCombo(label, parent);
	for(const auto &c : kConditions) {
		combo->combo()->addItem(c.first, c.second);
	}
	return combo;
}

gui::MenuSpinbox *samplesSpin(const QString &name, int value, int max, QWidget *parent)
{
	auto *s = new gui::MenuSpinbox(name, value, QStringLiteral("samples"), kMinSamples, max, true, false, true,
				       parent);
	s->setIncrementMode(gui::MenuSpinbox::IS_125);
	s->setCircleEnabled(true);
	return s;
}

gui::MenuSpinbox *traceHeightSpin(int value, QWidget *parent)
{
	auto *s = new gui::MenuSpinbox(QObject::tr("Trace height"), value, QStringLiteral("px"), kMinTracePx,
				       kMaxTracePx, true, false, true, parent);
	s->setIncrementMode(gui::MenuSpinbox::IS_FIXED);
	s->setScaleRange(1, 1);
	return s;
}
} // namespace

M2kLogicController::M2kLogicController(ToolMenuEntry *tme, M2kContext *ctx, const QString &uri, QObject *parent)
	: M2kInstrumentController(tme, ctx, QStringLiteral("adalm2000-digital-in:") + uri, tr("Logic Analyzer"), parent)
{}

M2kLogicController::~M2kLogicController()
{
	AcqInstrumentController::stop();
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		delete c;
	}
	qDeleteAll(m_decodes);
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
	m_source->set(dev, "sample_rate_in", rateValue(m_sampleRate), M2kSource::Reopen);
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
	setupChannels();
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
	m_trigStatus = new QLabel(trig);
	m_trigStatus->setAttribute(Qt::WA_TransparentForMouseEvents);
	Style::setStyle(m_trigStatus, style::properties::label::subtle);
	connect(trig, &QAbstractButton::toggled, m_trigStatus, [this](bool selected) {
		Style::setStyle(m_trigStatus, style::properties::label::subtle,
				selected ? QVariant(QStringLiteral("selected")) : QVariant(true));
	});
	auto *nameCol = new QVBoxLayout();
	nameCol->setSpacing(0);
	const int at = trig->layout()->indexOf(trig->label());
	trig->layout()->removeWidget(trig->label());
	trig->layout()->insertLayout(at, nameCol);
	nameCol->addWidget(trig->label());
	nameCol->addWidget(m_trigStatus);
	QMargins m = trig->layout()->contentsMargins();
	m.setTop(m.top() / 2);
	m.setBottom(m.bottom() / 2);
	trig->layout()->setContentsMargins(m);
	m_trigWaitTimer = new QTimer(this);
	m_trigWaitTimer->setSingleShot(true);
	connect(m_trigWaitTimer, &QTimer::timeout, this, [this]() { setTriggerStatus(tr("Waiting")); });
	setTriggerStatus(tr("Stop"));
	it->addMenuPage(QStringLiteral("trigger"), buildTriggerPage());
	addHoverButton(tr("Cursors"), buildCursorsPage());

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
		syncDecoderRates();
	});

	setupCalibrationGate();
	applySweep();
	applyTrackScroll();
	general->click();
}

void M2kLogicController::setupDecoders()
{
	createDecoders();
	InstrumentTemplate *it = m_ui->shell();
	MenuControlButton *row = it->addChannelRow(it->addChannelGroup(kDecodersGroup), tr("Add decoder"), QColor(),
						   QStringLiteral("decoders"));
	row->checkBox()->setVisible(false);
	MenuSectionCollapseWidget *section = it->createMenuSection(tr("DECODERS"), SO_CH);
	section->add(decoders());
	it->addMenuPage(QStringLiteral("decoders"), page(section));

	scopy::decoder::DecoderManager *mgr = decoders()->manager();
	mgr->setDecoderWindowSize(m_plotWindow);
	connect(mgr, &scopy::decoder::DecoderManager::outKeyAdded, this, &M2kLogicController::addDecode);
	connect(mgr, &scopy::decoder::DecoderManager::stagesRemoved, this,
		[this](const QString &, const QList<DataKey> &keys) { removeDecodes(keys); });
	connect(mgr, &scopy::decoder::DecoderManager::redecoded, this, [this]() {
		onCycleComplete();
		m_plot->replot();
	});
	connect(mgr, &scopy::decoder::DecoderManager::decoderAdded, this, &M2kLogicController::addDecoderRow,
		Qt::QueuedConnection);
	connect(mgr, &scopy::decoder::DecoderManager::decoderRemoved, this, &M2kLogicController::removeDecoderRow,
		Qt::QueuedConnection);

	QList<DataKey> keys;
	for(int pin = 0; pin < CHANNELS; ++pin) {
		keys.append(m_source->rawKey(M2kSource::Digital, pin));
	}
	decoders()->refreshKeys(keys);
}

void M2kLogicController::setupCenter()
{
	InstrumentTemplate *it = m_ui->shell();
	auto *center = new QWidget(m_ui);
	auto *lay = new QHBoxLayout(center);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(0);

	m_plot = new scopy::adc::AcqPlot(tr("Logic Analyzer"), scopy::adc::AcqPlotKind::Basic, 0, center);
	PlotWidget *pw = m_plot->plot();
	lay->addWidget(pw);
	m_scroll = new QScrollBar(Qt::Vertical, center);
	m_scroll->setVisible(false);
	lay->addWidget(m_scroll);
	it->setCenterWidget(center);

	pw->navigator()->setYAxesEn(false);
	m_continuityWarning = pw->getPlotInfo()->addLabelInfo(IP_LEFT, IP_BOTTOM);
	m_continuityWarning->setText(tr("Data might not be continuous, lower the sample rate or the plot window"));
	Style::setStyle(m_continuityWarning, style::properties::label::warning);
	m_continuityWarning->setIndent(kWarningIndentPx);
	pw->xAxis()->setVisible(false);
	pw->yAxis()->setVisible(false);
	pw->plot()->canvas()->installEventFilter(this);
	connect(m_scroll, &QScrollBar::valueChanged, this, &M2kLogicController::applyTrackScroll);

	const int tracksTop = kTopPx + 2 * (QFontMetrics(QApplication::font()).height() + kInfoSpacingPx);
	for(int pin = 0; pin < CHANNELS; ++pin) {
		scopy::adc::AcqChannel::Args args;
		args.store = m_ui->store();
		args.engine = m_ui->engine();
		args.key = m_source->rawKey(M2kSource::Digital, pin);
		args.info = m_ui->engine()->streamInfo(args.key).value_or(scopy::acq::StreamInfo{});
		args.uid = m_uid++;
		m_dio[pin] = new scopy::adc::AcqDigitalChannel(args);
		m_dio[pin]->setName(args.info.label);
		m_plot->addChannelRef(m_dio[pin]);
		m_dio[pin]->attach(m_plot);
		m_dio[pin]->setKeyPresent(true);
		m_dio[pin]->setTriggerHeadroom(false);
		m_dio[pin]->xAxis()->setUnit(QStringLiteral("s"));
		m_dio[pin]->handle()->setPositionSilent(-(tracksTop + pin * (m_dio[pin]->traceHeight() + kTrackGapPx)));
	}

	PlotAxis *x = m_dio[0]->xAxis()->plotAxis();
	x->getFormatter()->setTrimZeroes(true);
	x->setVisible(true);
	if(auto *div = pw->getPlotInfo()->findChild<HDivInfo *>()) {
		div->onRectChanged();
	}
	QwtScaleWidget *scale = pw->plot()->axisWidget(x->axisId());
	const int labelPx = QFontMetrics(scale->font()).horizontalAdvance(QStringLiteral("-888.888 ms"));
	scale->setMinBorderDist(labelPx / 2, labelPx / 2);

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

void M2kLogicController::setupChannels()
{
	InstrumentTemplate *it = m_ui->shell();
	MenuSectionCollapseWidget *group = it->addChannelGroup(kChannelsGroup);
	for(int pin = 0; pin < CHANNELS; ++pin) {
		const QString menuId = QStringLiteral("dio:%1").arg(pin);
		MenuControlButton *row = it->addChannelRow(group, m_dio[pin]->name(), m_dio[pin]->color(), menuId, 0,
							   InstrumentTemplate::CRS_SMALL);
		it->addMenuPage(menuId, buildChannelPage(pin));
		row->checkBox()->setChecked(true);
		connect(row->checkBox(), &QAbstractButton::toggled, this, [this, pin](bool on) {
			m_dio[pin]->setEnabled(on);
			m_source->enableChannel(M2kSource::channelId(M2kSource::Digital, pin), on);
			applyTrackScroll();
			updateRunEnabled();
		});
		connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, row, &MenuControlButton::setName);
		connect(m_dio[pin], &scopy::adc::AcqChannel::colorChanged, row, &MenuControlButton::setColor);
		m_chRow[pin] = row;
	}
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

	using scopy::adc::AcqPlot;
	MenuSectionCollapseWidget *view =
		m_plot->createViewSection(m_ui->shell(), AcqPlot::ViewGrid | AcqPlot::ViewBuffers);
	m_samplesSwitch = new MenuOnOffSwitch(tr("Show sample points"), view, false);
	view->add(m_samplesSwitch);
	gui::MenuSpinbox *heights = traceHeightSpin(m_dio[0]->traceHeight(), view);
	view->add(heights);
	connect(heights, &gui::MenuSpinbox::valueChanged, this, [this](double v) {
		for(int pin = 0; pin < CHANNELS; ++pin) {
			setTraceHeight(pin, qRound(v));
		}
	});
	connect(m_samplesSwitch->onOffswitch(), &QAbstractButton::toggled, this, &M2kLogicController::setShowSamples);

	auto *w = new QWidget();
	auto *lay = new QVBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);

	lay->addWidget(section);
	lay->addWidget(view);
	lay->addStretch();
	return w;
}

QWidget *M2kLogicController::buildTriggerPage()
{
	InstrumentTemplate *it = m_ui->shell();
	auto *w = new QWidget();
	auto *lay = new QVBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);

	MenuSectionCollapseWidget *logic = it->createMenuSection(tr("TRIGGER"), SO_DEV, w);
	m_autoCombo = new MenuCombo(tr("Mode"), logic);
	m_autoCombo->combo()->addItems({tr("Normal"), tr("Auto")});
	logic->add(m_autoCombo);
	connect(m_autoCombo->combo(), &QComboBox::currentIndexChanged, this, &M2kLogicController::applyAutoTrigger);
	m_modeCombo = new MenuCombo(tr("Trigger logic"), logic);
	m_modeCombo->combo()->addItems({QStringLiteral("OR"), QStringLiteral("AND")});
	logic->add(m_modeCombo);
	auto *grid = new QWidget(logic);
	auto *gridLay = new QGridLayout(grid);
	gridLay->setContentsMargins(0, 0, 0, 0);
	const int rows = (CHANNELS + 1) / 2;
	for(int pin = 0; pin < CHANNELS; ++pin) {
		m_trigger[pin] = conditionCombo(m_dio[pin]->name(), grid);
		connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, m_trigger[pin]->label(), &QLabel::setText);
		connect(m_trigger[pin]->combo(), &QComboBox::currentIndexChanged, this,
			[this, pin](int i) { setTriggerCondition(pin, i); });
		gridLay->addWidget(m_trigger[pin], pin % rows, pin / rows);
	}
	logic->add(grid);
	lay->addWidget(logic);
	connect(m_modeCombo->combo(), &QComboBox::currentIndexChanged, this, [this](int mode) {
		m_source->set(digital(), "trigger_mode", trigger::toName(trigger::DIGITAL_MODE_OPTIONS, mode),
			      M2kSource::Restart);
	});

	MenuSectionCollapseWidget *ext = it->createMenuSection(tr("EXTERNAL TRIGGER"), SO_DEV, w);
	m_extSwitch = new MenuOnOffSwitch(tr("Enable"), ext, false);
	m_extSourceCombo = new MenuCombo(tr("Source"), ext);
	m_extSourceCombo->combo()->addItem(tr("External Trigger In"), kSourceTriggerIn);
	m_extSourceCombo->combo()->addItem(tr("Oscilloscope"), kSourceAnalogIn);
	m_extConditionCombo = conditionCombo(tr("Condition"), ext);
	ext->add(m_extSwitch);
	ext->add(m_extSourceCombo);
	ext->add(m_extConditionCombo);
	if(!hasExternalTrigger()) {
		auto *warning = new QLabel(tr("The firmware does not support external triggering."), ext);
		warning->setWordWrap(true);
		Style::setStyle(warning, style::properties::label::subtle);
		ext->add(warning);
		m_extSwitch->setEnabled(false);
	}
	lay->addWidget(ext);
	lay->addStretch();

	auto applyExternal = [this]() {
		if(!hasExternalTrigger()) {
			return;
		}
		const bool on = m_extSwitch->onOffswitch()->isChecked();
		const int source = m_extSourceCombo->combo()->currentData().toInt();
		const bool fromScope = source == kSourceAnalogIn;
		m_extSourceCombo->setEnabled(on);
		m_extConditionCombo->setEnabled(on && !fromScope);
		const bool armed = on && m_trigEnable->isChecked();
		const int condition = !armed || fromScope ? trigger::DIGITAL_CONDITION_NONE
							  : m_extConditionCombo->combo()->currentData().toInt();
		m_source->set(digital(), "trigger_source",
			      trigger::toName(trigger::DIGITAL_SOURCE_OPTIONS, armed ? source : kSourceNone),
			      M2kSource::Restart);
		m_source->set(digital(), "trigger_external_condition",
			      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS, condition), M2kSource::Restart);
	};
	connect(m_extSwitch->onOffswitch(), &QAbstractButton::toggled, this, applyExternal);
	connect(m_trigEnable, &QAbstractButton::toggled, this, [this, applyExternal]() {
		setTriggerStatus(m_ui->engine()->isRunning() ? tr("Waiting") : tr("Stop"));
		for(int pin = 0; pin < CHANNELS; ++pin) {
			setTriggerCondition(pin, triggerCondition(pin));
		}
		applyExternal();
		applyAutoTrigger();
		applyXTransform();
	});
	connect(m_extSourceCombo->combo(), &QComboBox::currentIndexChanged, this, applyExternal);
	connect(m_extConditionCombo->combo(), &QComboBox::currentIndexChanged, this, applyExternal);
	m_extSourceCombo->setEnabled(false);
	m_extConditionCombo->setEnabled(false);
	applyAutoTrigger();
	return w;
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

QWidget *M2kLogicController::buildCursorsPage()
{
	MenuSectionCollapseWidget *section = m_ui->shell()->createMenuSection(tr("CURSORS"), SO_VIEW);
	CursorSettings *settings = m_plot->cursorSettings(section);
	settings->setXOnly(true);
	settings->getXEn()->setChecked(false);
	m_plot->setShowCursors(true);
	section->add(settings);
	return page(section);
}

QWidget *M2kLogicController::buildChannelPage(int pin)
{
	MenuSectionCollapseWidget *section = m_ui->shell()->createMenuSection(tr("CHANNEL"), SO_VIEW);
	auto *name = new MenuLineEdit(section);
	name->edit()->setText(m_dio[pin]->name());
	connect(name->edit(), &QLineEdit::editingFinished, this,
		[this, pin, name]() { setChannelName(pin, name->edit()->text()); });
	connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, name->edit(), &QLineEdit::setText);

	auto *color = new QPushButton(tr("Color"), section);
	Style::setStyle(color, style::properties::button::borderButton);
	connect(color, &QAbstractButton::clicked, this, [this, pin]() {
		const bool native = Preferences::get("general_use_native_dialogs").toBool();
		const QColor c = QColorDialog::getColor(m_dio[pin]->color(), m_ui, tr("Channel color"),
							native ? QColorDialog::ColorDialogOptions()
							       : QColorDialog::DontUseNativeDialog);
		if(c.isValid()) {
			setChannelColor(pin, c);
		}
	});

	gui::MenuSpinbox *height = traceHeightSpin(m_dio[pin]->traceHeight(), section);
	connect(height, &gui::MenuSpinbox::valueChanged, this,
		[this, pin](double v) { setTraceHeight(pin, qRound(v)); });
	m_heightSpin[pin] = height;

	section->add(name);
	section->add(color);
	section->add(height);
	return page(section);
}

void M2kLogicController::onStarted()
{
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->refreshSampleRate();
		c->reset();
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->reset();
	}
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
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->pull(m_plotWindow);
	}
	if(delayChanged && !isStreaming()) {
		const int pending = m_dragDelay;
		m_dragDelay = m_shownDelay;
		shiftToDelay(pending);
	}
	QList<int> rows;
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->pull(m_plotWindow);
		rows.append(d->rowCount());
	}
	if(rows != m_decodeRowCounts) {
		m_decodeRowCounts = rows;
		applyTrackScroll();
	}
	m_dirty = true;
}

void M2kLogicController::onStopped()
{
	m_frameTimer->stop();
	onCycleComplete();
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->onStopped();
	}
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
		m_source->set(digital(), "sample_rate_in", rateValue(hz), M2kSource::Reopen);
		applyXTransform();
		syncDecoderRates();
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
	PlotAxis *x = m_dio[0]->xAxis()->plotAxis();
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

unsigned M2kLogicController::kernelBuffers() const
{
	if(!isStreaming()) {
		return 1;
	}
	const qint64 needed = (qint64(m_plotWindow) + m_bufferSize - 1) / m_bufferSize;
	const qint64 fit = std::min<qint64>(kMaxKernelBuffers, kMaxKernelSamples / m_bufferSize);
	return static_cast<unsigned>(std::clamp<qint64>(needed, kMinKernelBuffers, fit));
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
	m_source->setKernelBuffers(M2kSource::Digital, kernelBuffers());
	m_bufferSpin->setValueSilent(m_bufferSize);
	m_windowSpin->setValueSilent(m_plotWindow);
	m_delaySpin->setEnabled(!streaming);
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->reclaimDepth(m_plotWindow);
	}
	if(decoders()) {
		decoders()->manager()->setDecoderWindowSize(m_plotWindow);
	}
	applyXTransform();
}

void M2kLogicController::applyXTransform()
{
	const double sr = m_sampleRate;
	const bool streaming = isStreaming();
	const double offset = timeOffset();
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->setXTransform(offset, 1.0 / sr);
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->setXTransform(offset, 1.0 / sr);
	}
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

void M2kLogicController::addDecode(const DataKey &key)
{
	scopy::adc::AcqChannel::Args args;
	args.store = m_ui->store();
	args.engine = m_ui->engine();
	args.key = key;
	args.info = m_ui->engine()->streamInfo(key).value_or(scopy::acq::StreamInfo{});
	args.info.kind = scopy::acq::ReprKind::Annotations;
	args.uid = m_uid++;
	QFont title = QApplication::font();
	title.setBold(true);
	const int top = contentBottomPx() + QFontMetrics(title).height() + 4;
	auto *ch = new scopy::adc::AcqAnnotationChannel(args);
	ch->setName(args.info.label.isEmpty() ? key.channelId() : args.info.label);
	m_plot->addChannelRef(ch);
	ch->attach(m_plot);
	ch->reclaimDepth(m_plotWindow);
	ch->setKeyPresent(true);
	ch->xAxis()->setUnit(QStringLiteral("s"));
	ch->handle()->setPositionSilent(-top);
	for(const scopy::decoder::DecoderInstance &d : decoders()->manager()->decoders()) {
		if(d.outKeys.contains(key) && m_decoderRows.contains(d.uid)) {
			ch->setEnabled(m_decoderRows[d.uid]->checkBox()->isChecked());
		}
	}
	m_decodes.append(ch);
	applyXTransform();
	applyTrackScroll();
}

void M2kLogicController::addDecoderRow(const QString &uid)
{
	scopy::decoder::DecoderEditor *editor = decoders()->editor(uid);
	if(!editor) {
		return;
	}
	InstrumentTemplate *it = m_ui->shell();
	const QString menuId = QStringLiteral("decoder:") + uid;
	const QString title = decoderTitle(uid);
	MenuSectionCollapseWidget *section = it->createMenuSection(title.toUpper(), SO_CH);
	section->add(editor);
	it->addMenuPage(menuId, page(section));
	MenuControlButton *row = it->addChannelRow(it->addChannelGroup(kDecodersGroup), title, QColor(), menuId, 0,
						   InstrumentTemplate::CRS_SMALL);
	row->checkBox()->setChecked(true);
	connect(row->checkBox(), &QAbstractButton::toggled, this, [this, uid](bool on) {
		scopy::decoder::DecoderInstance *d = decoders()->manager()->find(uid);
		if(!d) {
			return;
		}
		if(d->proc) {
			d->proc->setEnabled(on);
		}
		for(scopy::adc::AcqAnnotationChannel *c : std::as_const(m_decodes)) {
			if(d->outKeys.contains(c->key())) {
				c->setEnabled(on);
			}
		}
		m_plot->replot();
	});
	m_decoderRows.insert(uid, row);
	editor->setSampleRate(m_sampleRate);
	row->click();
}

QString M2kLogicController::decoderTitle(const QString &uid) const
{
	auto root = [](const scopy::decoder::DecoderInstance &d) {
		return d.stageIds.isEmpty() ? d.uid : d.stageIds.first();
	};
	const scopy::decoder::DecoderInstance *self = decoders()->manager()->find(uid);
	const QString id = self ? root(*self) : uid;
	int same = 0;
	for(const scopy::decoder::DecoderInstance &d : decoders()->manager()->decoders()) {
		if(d.uid == uid) {
			break;
		}
		same += root(d) == id;
	}
	QString name = decoders()->catalog() ? decoders()->catalog()->info(id).name : QString();
	if(name.isEmpty()) {
		name = id;
	}
	return same == 0 ? name : QStringLiteral("%1 %2").arg(name).arg(same + 1);
}

void M2kLogicController::removeDecoderRow(const QString &uid)
{
	if(MenuControlButton *row = m_decoderRows.take(uid)) {
		m_ui->shell()->removeChannelRow(m_ui->shell()->addChannelGroup(kDecodersGroup), row,
						QStringLiteral("decoder:") + uid, true);
	}
}

void M2kLogicController::removeDecodes(const QList<DataKey> &keys)
{
	for(int i = m_decodes.size() - 1; i >= 0; --i) {
		if(keys.contains(m_decodes[i]->key())) {
			m_plot->removeChannelRef(m_decodes[i]);
			delete m_decodes.takeAt(i);
		}
	}
	applyTrackScroll();
}

void M2kLogicController::syncDecoderRates()
{
	if(!decoders()) {
		return;
	}
	for(const scopy::decoder::DecoderInstance &d : decoders()->manager()->decoders()) {
		if(scopy::decoder::DecoderEditor *editor = decoders()->editor(d.uid)) {
			editor->setSampleRate(m_sampleRate);
		}
	}
}

int M2kLogicController::contentBottomPx() const
{
	int bottom = 0;
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		if(c->isEnabled()) {
			bottom = std::max(bottom, qRound(-c->handle()->getPosition()) + c->traceHeight() + kTrackGapPx);
		}
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		const int rows = std::max(1, d->rowCount());
		bottom = std::max(bottom, qRound(-d->handle()->getPosition()) + rows * kDecodeRowPx + kDecodeGapPx);
	}
	return bottom;
}

void M2kLogicController::applyTrackScroll()
{
	const int h = std::max(1, m_plot->plot()->plot()->canvas()->height());
	const int content = contentBottomPx();
	{
		QSignalBlocker block(m_scroll);
		m_scroll->setRange(0, std::max(0, content - h));
		m_scroll->setPageStep(h);
		m_scroll->setVisible(content > h);
	}
	const int top = m_scroll->value();
	m_plot->digitalAxis()->setInterval(-(top + h), -top);
	m_plot->replot();
}

bool M2kLogicController::eventFilter(QObject *watched, QEvent *event)
{
	if(event->type() == QEvent::Resize) {
		applyTrackScroll();
	}
	return AcqInstrumentController::eventFilter(watched, event);
}

void M2kLogicController::setChannelEnabled(int pin, bool on) { m_chRow[pin]->checkBox()->setChecked(on); }

bool M2kLogicController::isChannelEnabled(int pin) const { return m_dio[pin]->isEnabled(); }

void M2kLogicController::setChannelName(int pin, const QString &name)
{
	m_dio[pin]->setName(name.isEmpty() ? QStringLiteral("DIO %1").arg(pin) : name);
}

QString M2kLogicController::channelName(int pin) const { return m_dio[pin]->name(); }

void M2kLogicController::setChannelColor(int pin, const QColor &color)
{
	if(color.isValid()) {
		m_dio[pin]->setColor(color);
		m_plot->replot();
	}
}

void M2kLogicController::setShowSamples(bool on)
{
	m_samplesSwitch->onOffswitch()->setChecked(on);
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->setShowSamples(on);
	}
	m_plot->replot();
}

bool M2kLogicController::showSamples() const { return m_samplesSwitch->onOffswitch()->isChecked(); }

QColor M2kLogicController::channelColor(int pin) const { return m_dio[pin]->color(); }

void M2kLogicController::setTraceHeight(int pin, int px)
{
	px = std::clamp(px, kMinTracePx, kMaxTracePx);
	const int delta = px - m_dio[pin]->traceHeight();
	m_heightSpin[pin]->setValueSilent(px);
	if(delta == 0) {
		return;
	}
	const double top = m_dio[pin]->handle()->getPosition();
	auto shift = [top, delta](PlotAxisHandle *h) {
		if(h->getPosition() < top) {
			h->setPositionSilent(h->getPosition() - delta);
		}
	};
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		shift(c->handle());
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		shift(d->handle());
	}
	m_dio[pin]->setTraceHeight(px);
	applyTrackScroll();
}

int M2kLogicController::traceHeight(int pin) const { return m_dio[pin]->traceHeight(); }

void M2kLogicController::setTriggerCondition(int pin, int index)
{
	if(pin < 0 || pin >= CHANNELS || index < 0 || index >= kConditions.size()) {
		return;
	}
	{
		QSignalBlocker block(m_trigger[pin]->combo());
		m_trigger[pin]->combo()->setCurrentIndex(index);
	}
	m_source->set(m_source->channel(M2kSource::Digital, pin), "trigger_condition",
		      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS,
				      m_trigEnable->isChecked() ? kConditions[index].second
								: trigger::DIGITAL_CONDITION_NONE),
		      M2kSource::Restart);
}

bool M2kLogicController::canRun() const
{
	return std::any_of(std::begin(m_dio), std::end(m_dio),
			   [](scopy::adc::AcqDigitalChannel *c) { return c->isEnabled(); });
}

int M2kLogicController::triggerCondition(int pin) const { return m_trigger[pin]->combo()->currentIndex(); }

void M2kLogicController::exportFile()
{
	const QString csv = tr("Comma-separated values files (*.csv)");
	const QString vcd = tr("Value Change Dump (*.vcd)");
	const QString ann = tr("Decoder annotations (*.csv)");
	QString filter;
	const bool native = Preferences::get("general_use_native_dialogs").toBool();
	QString path =
		QFileDialog::getSaveFileName(m_ui, tr("Export"), QString(), csv + ";;" + vcd + ";;" + ann, &filter,
					     native ? QFileDialog::Options() : QFileDialog::DontUseNativeDialog);
	if(path.isEmpty()) {
		return;
	}
	const QString ext = filter == vcd ? QStringLiteral(".vcd") : QStringLiteral(".csv");
	if(!path.endsWith(ext, Qt::CaseInsensitive)) {
		path += ext;
	}
	if(!(filter == ann ? exportAnnotations(path) : exportData(path))) {
		StatusBarManager::pushMessage(tr("Logic Analyzer: export failed"));
	}
}

QPair<int, int> M2kLogicController::exportRange(int n) const
{
	PlotAxis *x = m_dio[0]->xAxis()->plotAxis();
	const double offset = timeOffset();
	const double lo = (std::min(x->visibleMin(), x->visibleMax()) - offset) * m_sampleRate;
	const double hi = (std::max(x->visibleMin(), x->visibleMax()) - offset) * m_sampleRate;
	return {std::clamp(static_cast<int>(std::floor(lo)), 0, n),
		std::clamp(static_cast<int>(std::floor(hi)) + 1, 0, n)};
}

bool M2kLogicController::exportData(const QString &path) const
{
	QList<int> pins;
	QList<QVector<quint8>> bits;
	for(int pin = 0; pin < CHANNELS; ++pin) {
		if(!m_dio[pin]->isEnabled()) {
			continue;
		}
		QVector<quint8> b = m_ui->store()->windowAs<QVector<quint8>>(m_source->rawKey(M2kSource::Digital, pin),
									     m_plotWindow);
		if(!b.isEmpty()) {
			pins.append(pin);
			bits.append(std::move(b));
		}
	}
	if(pins.isEmpty()) {
		return false;
	}
	int n = bits.first().size();
	for(const QVector<quint8> &b : std::as_const(bits)) {
		n = std::min(n, static_cast<int>(b.size()));
	}
	for(QVector<quint8> &b : bits) {
		b = b.mid(b.size() - n);
	}
	const auto [first, last] = exportRange(n);
	if(first >= last) {
		return false;
	}

	QFile file(path);
	if(!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		return false;
	}
	QTextStream out(&file);
	const double sr = m_sampleRate;
	const double offset = timeOffset();

	if(!path.endsWith(QStringLiteral(".vcd"), Qt::CaseInsensitive)) {
		out << "Time (s)";
		for(int pin : std::as_const(pins)) {
			out << "," << csvField(channelName(pin));
		}
		out << "\n";
		for(int s = first; s < last; ++s) {
			out << QString::number(offset + s / sr, 'g', 12);
			for(const QVector<quint8> &b : std::as_const(bits)) {
				out << "," << int(b[s]);
			}
			out << "\n";
		}
		out.flush();
		return out.status() == QTextStream::Ok;
	}

	auto id = [](int i) { return QChar('!' + i); };
	out << "$date " << QDateTime::currentDateTime().toString() << " $end\n";
	out << "$version Scopy $end\n";
	out << "$comment " << last - first << " samples acquired at " << sr << " Hz, starting at "
	    << QString::number(offset + first / sr, 'g', 12) << " s $end\n";
	out << "$timescale 1 ns $end\n";
	out << "$scope module Scopy $end\n";
	for(int i = 0; i < pins.size(); ++i) {
		const QString name = channelName(pins[i]).replace(QRegularExpression(QStringLiteral("\\s+")), "_");
		out << "$var wire 1 " << id(i) << " " << name << " $end\n";
	}
	out << "$upscope $end\n$enddefinitions $end\n";
	for(int s = first; s < last; ++s) {
		QString changes;
		for(int i = 0; i < bits.size(); ++i) {
			if(s == first || bits[i][s] != bits[i][s - 1]) {
				changes += QStringLiteral(" %1%2").arg(int(bits[i][s])).arg(id(i));
			}
		}
		if(!changes.isEmpty()) {
			out << "#" << std::llround((s - first) * 1e9 / sr) << changes << "\n";
		}
	}
	out << "#" << std::llround((last - first) * 1e9 / sr) << "\n";
	out.flush();
	return out.status() == QTextStream::Ok;
}

bool M2kLogicController::exportAnnotations(const QString &path) const
{
	const auto [first, last] = exportRange(m_plotWindow);
	const double sr = m_sampleRate;
	const double offset = timeOffset();
	QString csv;
	QTextStream out(&csv);
	bool any = false;
	for(const scopy::decoder::DecoderInstance &d : decoders()->manager()->decoders()) {
		for(int stage = 0; stage < d.outKeys.size(); ++stage) {
			const auto anns = m_ui->store()->latestAs<QVector<scopy::acq::Annotation>>(d.outKeys[stage]);
			QString name = decoderTitle(d.uid);
			if(stage > 0 && stage < d.stageIds.size()) {
				name += QStringLiteral(" / ") + decoders()->catalog()->info(d.stageIds[stage]).name;
			}
			for(const scopy::acq::Annotation &a : anns.value_or(QVector<scopy::acq::Annotation>{})) {
				if(static_cast<qint64>(a.endSample) < first ||
				   static_cast<qint64>(a.startSample) >= last) {
					continue;
				}
				out << QString::number(offset + a.startSample / sr, 'g', 12) << ","
				    << QString::number(offset + a.endSample / sr, 'g', 12) << "," << csvField(name)
				    << "," << csvField(a.klass) << "," << csvField(a.text) << "\n";
				any = true;
			}
		}
	}
	if(!any) {
		return false;
	}
	QFile file(path);
	if(!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
		return false;
	}
	QTextStream fileOut(&file);
	fileOut << "Start (s),End (s),Decoder,Row,Text\n" << csv;
	fileOut.flush();
	return fileOut.status() == QTextStream::Ok;
}

#include "moc_m2klogiccontroller.cpp"
