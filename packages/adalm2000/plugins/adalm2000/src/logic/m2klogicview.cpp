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

#include "m2klogicview.h"

#include "logicwidgets.h"
#include "m2kinstrumentcontroller.h"
#include "m2ksource.h"
#include "m2ktriggermath.h"

#include <core/acq_engine/acquisitionengine.h>
#include <core/acq_engine/datastore.h>
#include <core/acq_engine/externaldecoderprocessor.h>
#include <core/acq_ui/acqannotationchannel.h>
#include <core/acq_ui/acqaxis.h>
#include <core/acq_ui/acqdigitalchannel.h>
#include <core/acq_ui/acqinstrument.h>
#include <core/acq_ui/acqplot.h>
#include <core/decoder/decodermanager.h>
#include <core/decoder/decoderpanel.h>

#include <gui/instrumenttemplate.h>
#include <gui/plotaxis.h>
#include <gui/plotaxishandle.h>
#include <gui/plotnavigator.hpp>
#include <gui/plotwidget.h>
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
#include <pluginbase/preferences.h>
#include <pluginbase/statusbarmanager.h>

#include <component/channel.h>
#include <component/device.h>

#include <QApplication>
#include <QColorDialog>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFontMetrics>
#include <QLabel>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextStream>

#include <qwt_plot.h>
#include <qwt_scale_widget.h>

#include <algorithm>
#include <cmath>

using namespace scopy;
using namespace scopy::adalm2000;
using logicui::kMaxTracePx;
using logicui::kMinTracePx;
using scopy::acq::DataKey;

namespace {
constexpr int kTopPx = 8;
constexpr int kInfoSpacingPx = 6;
constexpr int kTrackGapPx = 2;
constexpr int kDecodeRowPx = 24;
constexpr int kDecodeGapPx = 6;
constexpr int kEmbeddedUid = 100;
const QStringList kLogic = {QStringLiteral("OR"), QStringLiteral("AND")};

QString csvField(QString text) { return QLatin1Char('"') + text.replace('"', QStringLiteral("\"\"")) + '"'; }
} // namespace

M2kLogicView::M2kLogicView(M2kSource *source, scopy::adc::AcqInstrument *ui, const QString &title, QObject *parent,
			   scopy::adc::AcqPlot *plot)
	: QObject(parent)
	, m_source(source)
	, m_ui(ui)
	, m_plot(plot)
	, m_embedded(plot != nullptr)
{
	if(!m_embedded) {
		m_widget = new QWidget(m_ui);
		auto *lay = new QHBoxLayout(m_widget);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		m_plot = new scopy::adc::AcqPlot(title, scopy::adc::AcqPlotKind::Basic, 0, m_widget);
		lay->addWidget(m_plot->plot());
		m_scroll = new QScrollBar(Qt::Vertical, m_widget);
		m_scroll->setVisible(false);
		lay->addWidget(m_scroll);
		m_plot->plot()->navigator()->setYAxesEn(false);
		m_plot->plot()->xAxis()->setVisible(false);
		m_plot->plot()->yAxis()->setVisible(false);
		connect(m_scroll, &QScrollBar::valueChanged, this, &M2kLogicView::layoutTracks);
	} else {
		m_uid = kEmbeddedUid;
	}
	PlotWidget *pw = m_plot->plot();
	pw->plot()->canvas()->installEventFilter(this);

	const int tracksTop = kTopPx + 2 * (QFontMetrics(QApplication::font()).height() + kInfoSpacingPx);
	for(int pin = 0; pin < PINS; ++pin) {
		m_pinOn[pin] = true;
		scopy::adc::AcqChannel::Args args;
		args.store = m_ui->store();
		args.engine = m_ui->engine();
		args.key = m_source->rawKey(M2kSource::Digital, pin);
		if(m_embedded) {
			args.xKey = scopy::acq::AcquisitionEngine::indexRampKey();
		}
		args.info = m_ui->engine()->streamInfo(args.key).value_or(scopy::acq::StreamInfo{});
		if(m_embedded) {
			args.info.colorIndex = M2kSource::ANALOG_CHANNELS + pin;
		}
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
	if(m_embedded) {
		return;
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
}

M2kLogicView::~M2kLogicView()
{
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		delete c;
	}
	qDeleteAll(m_decodes);
}

void M2kLogicView::setupPins(const QString &group)
{
	m_pinGroup = group;
	InstrumentTemplate *it = m_ui->shell();
	MenuSectionCollapseWidget *g = it->addChannelGroup(group);
	for(int pin = 0; pin < PINS; ++pin) {
		const QString menuId = QStringLiteral("dio:%1").arg(pin);
		MenuControlButton *row = it->addChannelRow(g, m_dio[pin]->name(), m_dio[pin]->color(), menuId, 0,
							   InstrumentTemplate::CRS_SMALL);
		it->addMenuPage(menuId, buildPinPage(pin));
		row->checkBox()->setChecked(m_pinOn[pin]);
		connect(row->checkBox(), &QAbstractButton::toggled, this,
			[this, pin](bool on) { setPinEnabled(pin, on); });
		connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, row, &MenuControlButton::setName);
		connect(m_dio[pin], &scopy::adc::AcqChannel::colorChanged, row, &MenuControlButton::setColor);
		m_row[pin] = row;
	}
}

QWidget *M2kLogicView::buildPinPage(int pin)
{
	MenuSectionCollapseWidget *section = m_ui->shell()->createMenuSection(tr("CHANNEL"), SO_VIEW);
	auto *name = new MenuLineEdit(section);
	name->edit()->setText(m_dio[pin]->name());
	connect(name->edit(), &QLineEdit::editingFinished, this,
		[this, pin, name]() { setPinName(pin, name->edit()->text()); });
	connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, name->edit(), &QLineEdit::setText);

	auto *nameRow = new QWidget(section);
	auto *nameLay = new QHBoxLayout(nameRow);
	nameLay->setContentsMargins(0, 0, 0, 0);
	auto *hint = new QLabel(defaultPinName(pin), nameRow);
	Style::setStyle(hint, style::properties::label::subtle);
	nameLay->addWidget(new QLabel(tr("Name:"), nameRow));
	nameLay->addWidget(name, 1);
	nameLay->addWidget(hint);

	auto *color = new QPushButton(tr("Color"), section);
	Style::setStyle(color, style::properties::button::borderButton);
	connect(color, &QAbstractButton::clicked, this, [this, pin]() {
		const bool native = Preferences::get("general_use_native_dialogs").toBool();
		const QColor c = QColorDialog::getColor(m_dio[pin]->color(), m_ui, tr("Channel color"),
							native ? QColorDialog::ColorDialogOptions()
							       : QColorDialog::DontUseNativeDialog);
		if(c.isValid()) {
			setPinColor(pin, c);
		}
	});

	gui::MenuSpinbox *height = logicui::traceHeightSpin(m_dio[pin]->traceHeight(), section);
	connect(height, &gui::MenuSpinbox::valueChanged, this,
		[this, pin](double v) { setTraceHeight(pin, qRound(v)); });
	m_heightSpin[pin] = height;

	section->add(nameRow);
	section->add(color);
	section->add(height);
	return M2kInstrumentController::page(section);
}

void M2kLogicView::addTriggerControls(MenuSectionCollapseWidget *section)
{
	m_logic = new MenuCombo(tr("Pin logic"), section);
	m_logic->combo()->addItems(kLogic);
	m_logic->combo()->setCurrentIndex(m_logicMode);
	section->add(m_logic);
	connect(m_logic->combo(), &QComboBox::currentIndexChanged, this, &M2kLogicView::setTriggerLogic);

	auto *grid = new QWidget(section);
	auto *gridLay = new QGridLayout(grid);
	gridLay->setContentsMargins(0, 0, 0, 0);
	const int rows = (PINS + 1) / 2;
	for(int pin = 0; pin < PINS; ++pin) {
		m_condition[pin] = logicui::conditionCombo(m_dio[pin]->name(), grid);
		connect(m_dio[pin], &scopy::adc::AcqChannel::nameChanged, m_condition[pin]->label(), &QLabel::setText);
		connect(m_condition[pin]->combo(), &QComboBox::currentIndexChanged, this,
			[this, pin](int i) { setCondition(pin, i); });
		gridLay->addWidget(m_condition[pin], pin % rows, pin / rows);
	}
	section->add(grid);
	m_noCondition = new QLabel(tr("No pin condition is set: the trigger fires immediately."), section);
	m_noCondition->setWordWrap(true);
	Style::setStyle(m_noCondition, style::properties::label::subtle);
	section->add(m_noCondition);
	updateWarning();
}

void M2kLogicView::updateWarning()
{
	if(!m_noCondition) {
		return;
	}
	bool any = false;
	for(int pin = 0; pin < PINS; ++pin) {
		any = any ||
			(m_condition[pin] &&
			 logicui::conditionValue(m_condition[pin]->combo()->currentIndex()) !=
				 trigger::DIGITAL_CONDITION_NONE);
	}
	m_noCondition->setVisible(m_armed && !any);
}

MenuSectionCollapseWidget *M2kLogicView::createViewSection()
{
	MenuSectionCollapseWidget *view = m_embedded ? m_ui->shell()->createMenuSection(tr("LOGIC VIEW"), SO_VIEW)
						     : m_plot->createViewSection(m_ui->shell());
	m_samplesSwitch = new MenuOnOffSwitch(tr("Show sample points"), view, false);
	view->add(m_samplesSwitch);
	gui::MenuSpinbox *heights = logicui::traceHeightSpin(m_dio[0]->traceHeight(), view);
	view->add(heights);
	connect(heights, &gui::MenuSpinbox::valueChanged, this, [this](double v) {
		for(int pin = 0; pin < PINS; ++pin) {
			setTraceHeight(pin, qRound(v));
		}
	});
	connect(m_samplesSwitch->onOffswitch(), &QAbstractButton::toggled, this, &M2kLogicView::setShowSamples);
	return view;
}

QWidget *M2kLogicView::buildCursorsPage()
{
	MenuSectionCollapseWidget *section = m_ui->shell()->createMenuSection(tr("CURSORS"), SO_VIEW);
	CursorSettings *settings = m_plot->cursorSettings(section);
	settings->setXOnly(true);
	settings->getXEn()->setChecked(false);
	m_plot->setShowCursors(true);
	section->add(settings);
	return M2kInstrumentController::page(section);
}

void M2kLogicView::setupDecoders(scopy::decoder::DecoderPanel *panel, const QString &group, int window)
{
	m_decoders = panel;
	m_decoderGroup = group;
	InstrumentTemplate *it = m_ui->shell();
	MenuControlButton *row =
		it->addChannelRow(it->addChannelGroup(group), tr("Add decoder"), QColor(), QStringLiteral("decoders"));
	row->checkBox()->setVisible(false);
	m_addDecoderRow = row;
	MenuSectionCollapseWidget *section = it->createMenuSection(tr("DECODERS"), SO_CH);
	section->add(m_decoders);
	it->addMenuPage(QStringLiteral("decoders"), M2kInstrumentController::page(section));

	scopy::decoder::DecoderManager *mgr = m_decoders->manager();
	mgr->setDecoderWindowSize(window);
	connect(mgr, &scopy::decoder::DecoderManager::outKeyAdded, this, &M2kLogicView::addDecode);
	connect(mgr, &scopy::decoder::DecoderManager::stagesRemoved, this,
		[this](const QString &, const QList<DataKey> &keys) { removeDecodes(keys); });
	connect(mgr, &scopy::decoder::DecoderManager::redecoded, this, [this]() {
		pull();
		m_plot->replot();
	});
	connect(mgr, &scopy::decoder::DecoderManager::decoderAdded, this, &M2kLogicView::addDecoderRow,
		Qt::QueuedConnection);
	connect(mgr, &scopy::decoder::DecoderManager::decoderRemoved, this, &M2kLogicView::removeDecoderRow,
		Qt::QueuedConnection);

	QList<DataKey> keys;
	for(int pin = 0; pin < PINS; ++pin) {
		keys.append(m_source->rawKey(M2kSource::Digital, pin));
	}
	m_decoders->refreshKeys(keys);
}

void M2kLogicView::updatePin(int pin)
{
	const bool on = m_active && m_pinOn[pin];
	m_source->enableChannel(M2kSource::channelId(M2kSource::Digital, pin), on);
	m_dio[pin]->setEnabled(on);
}

void M2kLogicView::setActive(bool on)
{
	if(m_active == on) {
		return;
	}
	m_active = on;
	for(int pin = 0; pin < PINS; ++pin) {
		updatePin(pin);
	}
	if(m_decoders) {
		for(const scopy::decoder::DecoderInstance &d : m_decoders->manager()->decoders()) {
			const bool row =
				!m_decoderRows.contains(d.uid) || m_decoderRows[d.uid]->checkBox()->isChecked();
			if(d.proc) {
				d.proc->setEnabled(on && row);
			}
			for(scopy::adc::AcqAnnotationChannel *c : std::as_const(m_decodes)) {
				if(d.outKeys.contains(c->key())) {
					c->setEnabled(on && row);
				}
			}
		}
	}
	layoutTracks();
}

bool M2kLogicView::hasPins() const
{
	return std::any_of(std::begin(m_dio), std::end(m_dio),
			   [](scopy::adc::AcqDigitalChannel *c) { return c->isEnabled(); });
}

void M2kLogicView::setPinEnabled(int pin, bool on)
{
	if(pin < 0 || pin >= PINS) {
		return;
	}
	m_pinOn[pin] = on;
	if(m_row[pin] && m_row[pin]->checkBox()->isChecked() != on) {
		QSignalBlocker block(m_row[pin]->checkBox());
		m_row[pin]->checkBox()->setChecked(on);
	}
	updatePin(pin);
	layoutTracks();
	Q_EMIT changed();
}

bool M2kLogicView::isPinEnabled(int pin) const { return m_pinOn[pin]; }

void M2kLogicView::setPinName(int pin, const QString &name)
{
	m_dio[pin]->setName(name.isEmpty() ? defaultPinName(pin) : name);
}

QString M2kLogicView::defaultPinName(int pin) { return QStringLiteral("DIO %1").arg(pin); }

QString M2kLogicView::pinName(int pin) const { return m_dio[pin]->name(); }

void M2kLogicView::setPinColor(int pin, const QColor &color)
{
	if(color.isValid()) {
		m_dio[pin]->setColor(color);
		m_plot->replot();
	}
}

QColor M2kLogicView::pinColor(int pin) const { return m_dio[pin]->color(); }

void M2kLogicView::setShowSamples(bool on)
{
	if(m_samplesSwitch && m_samplesSwitch->onOffswitch()->isChecked() != on) {
		QSignalBlocker block(m_samplesSwitch->onOffswitch());
		m_samplesSwitch->onOffswitch()->setChecked(on);
	}
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->setShowSamples(on);
	}
	m_plot->replot();
}

bool M2kLogicView::showSamples() const { return m_samplesSwitch && m_samplesSwitch->onOffswitch()->isChecked(); }

void M2kLogicView::setTraceHeight(int pin, int px)
{
	px = std::clamp(px, kMinTracePx, kMaxTracePx);
	const int delta = px - m_dio[pin]->traceHeight();
	if(m_heightSpin[pin]) {
		m_heightSpin[pin]->setValueSilent(px);
	}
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
	layoutTracks();
}

bool M2kLogicView::rowSelected() const
{
	const auto checked = [](const MenuControlButton *row) { return row && row->isChecked(); };
	return std::any_of(std::begin(m_row), std::end(m_row), checked) || checked(m_addDecoderRow) ||
		std::any_of(m_decoderRows.begin(), m_decoderRows.end(), checked);
}

int M2kLogicView::traceHeight(int pin) const { return m_dio[pin]->traceHeight(); }

void M2kLogicView::applyCondition(int pin)
{
	const int index = m_condition[pin] ? m_condition[pin]->combo()->currentIndex() : 0;
	m_source->set(m_source->channel(M2kSource::Digital, pin), "trigger_condition",
		      trigger::toName(trigger::DIGITAL_CONDITION_OPTIONS,
				      m_armed ? logicui::conditionValue(index) : trigger::DIGITAL_CONDITION_NONE),
		      M2kSource::Restart);
}

void M2kLogicView::setCondition(int pin, int index)
{
	if(pin < 0 || pin >= PINS || index < 0 || index >= logicui::conditionCount() || !m_condition[pin]) {
		return;
	}
	{
		QSignalBlocker block(m_condition[pin]->combo());
		m_condition[pin]->combo()->setCurrentIndex(index);
	}
	applyCondition(pin);
	updateWarning();
}

int M2kLogicView::condition(int pin) const { return m_condition[pin] ? m_condition[pin]->combo()->currentIndex() : 0; }

void M2kLogicView::setArmed(bool on)
{
	m_armed = on;
	for(int pin = 0; pin < PINS; ++pin) {
		applyCondition(pin);
	}
	updateWarning();
}

void M2kLogicView::setTriggerLogic(int logic)
{
	m_logicMode = std::clamp(logic, 0, static_cast<int>(kLogic.size()) - 1);
	if(m_logic && m_logic->combo()->currentIndex() != m_logicMode) {
		QSignalBlocker block(m_logic->combo());
		m_logic->combo()->setCurrentIndex(m_logicMode);
	}
	m_source->set(m_source->device(M2kSource::Digital), "trigger_mode",
		      trigger::toName(trigger::DIGITAL_MODE_OPTIONS, m_logicMode), M2kSource::Restart);
}

int M2kLogicView::triggerLogic() const { return m_logicMode; }

void M2kLogicView::setTiming(double rate, int window, double offset)
{
	const bool rateChanged = rate != m_rate;
	m_rate = rate;
	m_window = window;
	m_offset = offset;
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->setXTransform(offset, 1.0 / rate);
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->setXTransform(offset, 1.0 / rate);
	}
	if(rateChanged) {
		syncDecoderRates();
	}
}

void M2kLogicView::setDepth(int window)
{
	m_window = window;
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->reclaimDepth(window);
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->reclaimDepth(window);
	}
	if(m_decoders) {
		m_decoders->manager()->setDecoderWindowSize(window);
	}
}

PlotAxis *M2kLogicView::xAxis() const { return m_dio[0]->xAxis()->plotAxis(); }

void M2kLogicView::onStarted()
{
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->refreshSampleRate();
		c->reset();
	}
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->reset();
	}
}

void M2kLogicView::pull()
{
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->pull(m_window);
	}
	QList<int> rows;
	for(scopy::adc::AcqAnnotationChannel *d : std::as_const(m_decodes)) {
		d->pull(m_window);
		rows.append(d->rowCount());
	}
	if(rows != m_decodeRowCounts) {
		m_decodeRowCounts = rows;
		layoutTracks();
	}
}

void M2kLogicView::onStopped()
{
	for(scopy::adc::AcqDigitalChannel *c : m_dio) {
		c->onStopped();
	}
}

void M2kLogicView::addDecode(const DataKey &key)
{
	scopy::adc::AcqChannel::Args args;
	args.store = m_ui->store();
	args.engine = m_ui->engine();
	args.key = key;
	args.info = m_ui->engine()->streamInfo(key).value_or(scopy::acq::StreamInfo{});
	args.info.kind = scopy::acq::ReprKind::Annotations;
	if(m_embedded) {
		args.xKey = scopy::acq::AcquisitionEngine::indexRampKey();
	}
	args.uid = m_uid++;
	QFont title = QApplication::font();
	title.setBold(true);
	const int top = contentBottomPx() + QFontMetrics(title).height() + 4;
	auto *ch = new scopy::adc::AcqAnnotationChannel(args);
	ch->setName(args.info.label.isEmpty() ? key.channelId() : args.info.label);
	m_plot->addChannelRef(ch);
	ch->attach(m_plot);
	ch->reclaimDepth(m_window);
	ch->setKeyPresent(true);
	ch->xAxis()->setUnit(QStringLiteral("s"));
	ch->handle()->setPositionSilent(-top);
	for(const scopy::decoder::DecoderInstance &d : m_decoders->manager()->decoders()) {
		if(d.outKeys.contains(key) && m_decoderRows.contains(d.uid)) {
			ch->setEnabled(m_active && m_decoderRows[d.uid]->checkBox()->isChecked());
		}
	}
	m_decodes.append(ch);
	setTiming(m_rate, m_window, m_offset);
	layoutTracks();
}

void M2kLogicView::addDecoderRow(const QString &uid)
{
	scopy::decoder::DecoderEditor *editor = m_decoders->editor(uid);
	if(!editor) {
		return;
	}
	InstrumentTemplate *it = m_ui->shell();
	const QString menuId = QStringLiteral("decoder:") + uid;
	const QString title = decoderTitle(uid);
	MenuSectionCollapseWidget *section = it->createMenuSection(title.toUpper(), SO_CH);
	section->add(editor);
	it->addMenuPage(menuId, M2kInstrumentController::page(section));
	MenuControlButton *row = it->addChannelRow(it->addChannelGroup(m_decoderGroup), title, QColor(), menuId, 0,
						   InstrumentTemplate::CRS_SMALL);
	row->checkBox()->setChecked(true);
	connect(row->checkBox(), &QAbstractButton::toggled, this, [this, uid](bool on) {
		scopy::decoder::DecoderInstance *d = m_decoders->manager()->find(uid);
		if(!d) {
			return;
		}
		if(d->proc) {
			d->proc->setEnabled(m_active && on);
		}
		for(scopy::adc::AcqAnnotationChannel *c : std::as_const(m_decodes)) {
			if(d->outKeys.contains(c->key())) {
				c->setEnabled(m_active && on);
			}
		}
		m_plot->replot();
	});
	m_decoderRows.insert(uid, row);
	editor->setSampleRate(m_rate);
	row->click();
}

QString M2kLogicView::decoderTitle(const QString &uid) const
{
	auto root = [](const scopy::decoder::DecoderInstance &d) {
		return d.stageIds.isEmpty() ? d.uid : d.stageIds.first();
	};
	const scopy::decoder::DecoderInstance *self = m_decoders->manager()->find(uid);
	const QString id = self ? root(*self) : uid;
	int same = 0;
	for(const scopy::decoder::DecoderInstance &d : m_decoders->manager()->decoders()) {
		if(d.uid == uid) {
			break;
		}
		same += root(d) == id;
	}
	QString name = m_decoders->catalog() ? m_decoders->catalog()->info(id).name : QString();
	if(name.isEmpty()) {
		name = id;
	}
	return same == 0 ? name : QStringLiteral("%1 %2").arg(name).arg(same + 1);
}

void M2kLogicView::removeDecoderRow(const QString &uid)
{
	if(MenuControlButton *row = m_decoderRows.take(uid)) {
		m_ui->shell()->removeChannelRow(m_ui->shell()->addChannelGroup(m_decoderGroup), row,
						QStringLiteral("decoder:") + uid, true);
	}
}

void M2kLogicView::removeDecodes(const QList<DataKey> &keys)
{
	for(int i = m_decodes.size() - 1; i >= 0; --i) {
		if(keys.contains(m_decodes[i]->key())) {
			m_plot->removeChannelRef(m_decodes[i]);
			delete m_decodes.takeAt(i);
		}
	}
	layoutTracks();
}

void M2kLogicView::syncDecoderRates()
{
	if(!m_decoders) {
		return;
	}
	for(const scopy::decoder::DecoderInstance &d : m_decoders->manager()->decoders()) {
		if(scopy::decoder::DecoderEditor *editor = m_decoders->editor(d.uid)) {
			editor->setSampleRate(m_rate);
		}
	}
}

int M2kLogicView::contentBottomPx() const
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

int M2kLogicView::trackPosition(int pin) const { return qRound(-m_dio[pin]->handle()->getPosition()); }

void M2kLogicView::setTrackPosition(int pin, int px) { m_dio[pin]->handle()->setPositionSilent(-px); }

void M2kLogicView::layoutTracks()
{
	const int h = std::max(1, m_plot->plot()->plot()->canvas()->height());
	const int content = contentBottomPx();
	int top = 0;
	if(m_scroll) {
		{
			QSignalBlocker block(m_scroll);
			m_scroll->setRange(0, std::max(0, content - h));
			m_scroll->setPageStep(h);
			m_scroll->setVisible(content > h);
		}
		top = m_scroll->value();
	} else {
		top = std::max(-h / 2, content - h);
	}
	m_plot->digitalAxis()->setInterval(-(top + h), -top);
	m_plot->replot();
}

bool M2kLogicView::eventFilter(QObject *watched, QEvent *event)
{
	if(event->type() == QEvent::Resize) {
		layoutTracks();
	}
	return QObject::eventFilter(watched, event);
}

void M2kLogicView::exportDialog(QWidget *parent, const QString &title)
{
	const QString csv = tr("Comma-separated values files (*.csv)");
	const QString vcd = tr("Value Change Dump (*.vcd)");
	const QString ann = tr("Decoder annotations (*.csv)");
	QString filter;
	const bool native = Preferences::get("general_use_native_dialogs").toBool();
	QString path =
		QFileDialog::getSaveFileName(parent, tr("Export"), QString(), csv + ";;" + vcd + ";;" + ann, &filter,
					     native ? QFileDialog::Options() : QFileDialog::DontUseNativeDialog);
	if(path.isEmpty()) {
		return;
	}
	const QString ext = filter == vcd ? QStringLiteral(".vcd") : QStringLiteral(".csv");
	if(!path.endsWith(ext, Qt::CaseInsensitive)) {
		path += ext;
	}
	if(!(filter == ann ? exportAnnotations(path) : exportData(path))) {
		StatusBarManager::pushMessage(tr("%1: export failed").arg(title));
	}
}

QPair<int, int> M2kLogicView::exportRange(int n) const
{
	PlotAxis *x = m_dio[0]->xAxis()->plotAxis();
	const double lo = (std::min(x->visibleMin(), x->visibleMax()) - m_offset) * m_rate;
	const double hi = (std::max(x->visibleMin(), x->visibleMax()) - m_offset) * m_rate;
	return {std::clamp(static_cast<int>(std::floor(lo)), 0, n),
		std::clamp(static_cast<int>(std::floor(hi)) + 1, 0, n)};
}

bool M2kLogicView::exportData(const QString &path) const
{
	QList<int> pins;
	QList<QVector<quint8>> bits;
	for(int pin = 0; pin < PINS; ++pin) {
		if(!m_dio[pin]->isEnabled()) {
			continue;
		}
		QVector<quint8> b =
			m_ui->store()->windowAs<QVector<quint8>>(m_source->rawKey(M2kSource::Digital, pin), m_window);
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
	const double sr = m_rate;
	const double offset = m_offset;

	if(!path.endsWith(QStringLiteral(".vcd"), Qt::CaseInsensitive)) {
		out << "Time (s)";
		for(int pin : std::as_const(pins)) {
			out << "," << csvField(pinName(pin));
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
		const QString name = pinName(pins[i]).replace(QRegularExpression(QStringLiteral("\\s+")), "_");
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

bool M2kLogicView::exportAnnotations(const QString &path) const
{
	const auto [first, last] = exportRange(m_window);
	const double sr = m_rate;
	const double offset = m_offset;
	QString csv;
	QTextStream out(&csv);
	bool any = false;
	for(const scopy::decoder::DecoderInstance &d : m_decoders->manager()->decoders()) {
		for(int stage = 0; stage < d.outKeys.size(); ++stage) {
			const auto anns = m_ui->store()->latestAs<QVector<scopy::acq::Annotation>>(d.outKeys[stage]);
			QString name = decoderTitle(d.uid);
			if(stage > 0 && stage < d.stageIds.size()) {
				name += QStringLiteral(" / ") + m_decoders->catalog()->info(d.stageIds[stage]).name;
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

#include "moc_m2klogicview.cpp"
