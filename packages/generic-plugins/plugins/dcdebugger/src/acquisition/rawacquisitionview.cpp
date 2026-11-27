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

#include "rawacquisitionview.h"

#include "nodeactivity.h"
#include "nodepanel.h"
#include "generation/sampletable.h"
#include "readpolicy.h"
#include "sidesplitter.h"
#include "streamutils.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

#include <component/attribute.h>
#include <component/channel.h>
#include <component/device.h>
#include <component/inputstream.h>
#include <dcdebugger/style_properties.h>
#include <filemanager.h>
#include <hoverwidget.h>
#include <iiowidget.h>
#include <iiowidgetbuilder.h>
#include <menuonoffswitch.h>
#include <menuplotaxisrangecontrol.h>
#include <menusectionwidget.h>
#include <menuspinbox.h>
#include <plot_utils.hpp>
#include <plotaxis.h>
#include <plotchannel.h>
#include <plotlegend.h>
#include <plotnavigator.hpp>
#include <plotwidget.h>
#include <pluginbase/statusbarmanager.h>
#include <qcoro/qcorotask.h>
#include <style.h>
#include <stylehelper.h>
#include <toolbuttons.h>
#include <tooltemplate.h>

using namespace scopy;
using namespace scopy::dcdebugger;
using namespace scopy::component;

namespace {
const char *const SETTINGS_KEY = "settings";
} // namespace

RawAcquisitionView::RawAcquisitionView(InputStream *stream, QWidget *parent)
	: QWidget(parent)
	, m_stream(stream)
	, m_acq(new StreamAcquisition(stream, this))
{
	// The tree flags the stream while this runs.
	NodeActivity::instance()->track(stream, m_acq);
	m_sampleRateAttrs = memberSampleRates(stream, false);

	// Every member channel is acquired until unchecked.
	QList<int> all;
	for(Channel *ch : m_acq->channels()) {
		all.append(int(ch->streamIndex()));
	}
	m_acq->setEnabledChannels(all);

	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	// ToolTemplate starts with every container hidden.
	m_tool = new ToolTemplate(this);
	m_tool->layout()->setContentsMargins(0, 0, 0, 0);
	m_tool->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	m_tool->topContainer()->setVisible(true);
	m_tool->centralContainer()->setVisible(true);
	m_tool->topContainerMenuControl()->setVisible(false);
	lay->addWidget(m_tool);
	// Plot over the data table | Settings menu.
	m_sides = new SideSplitter(0, 300, QStringLiteral("rawacquisition/sides"), this);
	m_tool->addWidgetToCentralContainerHelper(m_sides);

	m_status = new QLabel("Stopped", this);
	m_status->setObjectName("rawAcquisitionStatus");
	Style::setStyle(m_status, style::properties::label::subtle);
	m_runBtn = new RunBtn(this);
	m_singleBtn = new SingleShotBtn(this);
	m_exportBtn = new QPushButton("Export...", this);
	m_exportBtn->setToolTip("Save what the plot shows as CSV");
	Style::setStyle(m_exportBtn, style::properties::dcdebugger::topButton);
	m_exportBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	auto *gearBtn = new GearBtn(this);
	gearBtn->setChecked(m_sides->isRightOpen());
	m_tool->addWidgetToTopContainerHelper(m_status, TTA_LEFT);
	m_tool->addWidgetToTopContainerHelper(m_runBtn, TTA_RIGHT);
	m_tool->addWidgetToTopContainerHelper(m_singleBtn, TTA_RIGHT);
	m_tool->addWidgetToTopContainerHelper(m_exportBtn, TTA_RIGHT);
	m_tool->addWidgetToTopContainerHelper(gearBtn, TTA_RIGHT);
	connect(m_exportBtn, &QPushButton::clicked, this, &RawAcquisitionView::exportData);

	buildPlot(); // before the settings: the Y-Axis section binds to its axis
	m_sides->rightStack()->add(SETTINGS_KEY, buildSettings(this));
	m_sides->rightStack()->show(SETTINGS_KEY);
	connect(gearBtn, &QPushButton::toggled, m_sides, &SideSplitter::setRightOpen);
	connect(m_sides, &SideSplitter::rightOpenChanged, gearBtn, &QAbstractButton::setChecked);

	connect(m_runBtn, &QPushButton::toggled, this, [this](bool on) {
		m_singleBtn->setEnabled(!on);
		if(on) {
			m_buffers = 0;
			m_acq->start(false);
		} else {
			m_acq->stop();
		}
	});
	connect(m_singleBtn, &QPushButton::toggled, this, [this](bool on) {
		m_runBtn->setEnabled(!on);
		if(on) {
			m_acq->start(true); // keeps counting: only Run restarts from 0
		}
	});
	connect(m_acq, &StreamAcquisition::runningChanged, this, &RawAcquisitionView::onRunningChanged);
	connect(m_acq, &StreamAcquisition::frameReady, this, &RawAcquisitionView::onFrame);
	connect(m_acq, &StreamAcquisition::errorOccurred, this, [this](const QString &msg) {
		setStatus(msg, true);
		StatusBarManager::pushMessage("DC Debugger: " + msg, 5000);
	});
	if(all.isEmpty()) {
		setStatus("This stream exposes no streamable channels.", true);
		m_runBtn->setEnabled(false);
		m_singleBtn->setEnabled(false);
	}
}

RawAcquisitionView::~RawAcquisitionView() = default;

QWidget *RawAcquisitionView::buildSettings(QWidget *parent)
{
	auto *scroll = new QScrollArea(parent);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setObjectName("rawAcquisitionSettingsMenu");
	auto *content = new QWidget(scroll);
	auto *lay = new QVBoxLayout(content);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);
	lay->addWidget(buildAcquisitionSection(content));
	lay->addWidget(buildYAxisSection(content));
	lay->addStretch();
	scroll->setWidget(content);
	return scroll;
}

QWidget *RawAcquisitionView::buildAcquisitionSection(QWidget *parent)
{
	MenuSectionCollapseWidget *section = makeSection("Acquisition", parent);
	QVBoxLayout *lay = section->contentLayout();
	lay->setSpacing(8);

	if(auto *dev = qobject_cast<Device *>(m_stream->parent())) {
		auto *devLabel = new QLabel(
			"Device: " + (dev->label().isEmpty() ? dev->name() : dev->name() + " (" + dev->label() + ")"),
			section);
		devLabel->setWordWrap(true);
		Style::setStyle(devLabel, style::properties::label::subtle);
		lay->addWidget(devLabel);
	}
	buildChannels(section, lay);

	m_samples = new gui::MenuSpinbox("Samples", double(m_acq->samples()), "", 2, 4 * 1024 * 1024, true, false,
					 false, section);
	m_samples->setObjectName("rawAcquisitionSamples");
	m_samples->setIncrementMode(gui::MenuSpinbox::IS_POW2);
	m_samples->setScalingEnabled(false);
	connect(m_samples, &gui::MenuSpinbox::valueChanged, this, [this](double v) {
		m_acq->setSamples(size_t(std::max(2.0, v)));
		applyXAxis();
		m_plot->replot();
	});
	lay->addWidget(m_samples);

	// One control for the stream: shows the first member's rate, a write is applied to every member.
	if(Attribute *first = m_sampleRateAttrs.value(0)) {
		IIOWidget *rate = IIOWidgetBuilder(section).attribute(first).title("Sample rate").buildSingle();
		if(rate) {
			rate->setObjectName("rawAcquisitionSampleRate");
			lay->addWidget(rate);
			if(!ReadPolicy::suppressed()) { // e.g. built by a "go to origin" from the log
				rate->readAsync();
			}
		}
		linkSampleRates(this, m_sampleRateAttrs, [this](const QString &msg) { setStatus(msg, true); });
	}
	return section;
}

QWidget *RawAcquisitionView::buildYAxisSection(QWidget *parent)
{
	MenuSectionCollapseWidget *section = makeSection("Y-Axis", parent);
	QVBoxLayout *lay = section->contentLayout();
	lay->setSpacing(8);

	m_yAutoscale = new MenuOnOffSwitch("AUTOSCALE", section, false);
	m_yAutoscale->setObjectName("rawAcquisitionYAutoscale");
	m_yAutoscale->onOffswitch()->setChecked(true);
	// Min / Max follow the axis both ways: autoscale and zoom show in them, an edit moves the axis.
	m_yRangeCtrl = new gui::MenuPlotAxisRangeControl(m_plot->yAxis(), section);
	m_yRangeCtrl->setEnabled(false);
	for(gui::MenuSpinbox *sb : {m_yRangeCtrl->minSpinbox(), m_yRangeCtrl->maxSpinbox()}) {
		sb->setScalingEnabled(false); // raw codes: no SI prefixes
	}
	lay->addWidget(m_yAutoscale);
	lay->addWidget(m_yRangeCtrl);

	connect(m_yAutoscale->onOffswitch(), &QAbstractButton::toggled, this, [this](bool on) {
		m_yRangeCtrl->setEnabled(!on);
		if(on) {
			render();
		}
	});
	connect(m_yRangeCtrl, &gui::MenuPlotAxisRangeControl::intervalChanged, this, [this]() { m_plot->replot(); });
	return section;
}

void RawAcquisitionView::buildChannels(QWidget *section, QVBoxLayout *lay)
{
	// The member channels the stream is opened with; each box has the color of its curve.
	const QList<Channel *> elems = m_acq->channels();
	if(elems.isEmpty()) {
		return; // the status says so
	}
	auto *title = new QLabel("Channels", section);
	Style::setStyle(title, style::properties::label::subtle);
	lay->addWidget(title);
	const QList<int> enabled = m_acq->enabledChannels();
	for(int i = 0; i < elems.size(); ++i) {
		Channel *el = elems[i];
		const QString id = el->id();
		auto *row = new QHBoxLayout();
		row->setSpacing(6);
		auto *box = new QCheckBox(section);
		StyleHelper::ColoredSquareCheckbox(box, QColor(StyleHelper::getChannelColor(i)),
						   "rawAcquisitionChannel:" + id);
		box->setFixedSize(16, 16);
		box->setChecked(enabled.contains(int(el->streamIndex())));
		auto *name = new QLabel(displayName(id), section);
		name->setToolTip(id);
		row->addWidget(box);
		row->addWidget(name);
		lay->addLayout(row);
		connect(box, &QCheckBox::toggled, this, &RawAcquisitionView::applyChannelSelection);
		m_channelBoxes.insert(id, box);
		m_channelIndex.insert(id, int(el->streamIndex()));
	}
}

void RawAcquisitionView::applyChannelSelection()
{
	QList<int> indices;
	for(auto it = m_channelBoxes.cbegin(); it != m_channelBoxes.cend(); ++it) {
		const bool on = it.value()->isChecked();
		if(on) {
			indices.append(m_channelIndex.value(it.key()));
		}
		if(PlotChannel *ch = m_plotChannels.value(it.key())) {
			on ? ch->enable() : ch->disable();
		}
	}
	// While running, the stream is reopened with the new set between two refills.
	m_acq->setEnabledChannels(indices);
	render();
}

void RawAcquisitionView::buildPlot()
{
	m_plot = new PlotWidget(this);
	m_plot->xAxis()->scaleDraw()->setFloatPrecision(0);
	m_plot->yAxis()->scaleDraw()->setFloatPrecision(0);
	m_plot->yAxis()->setInterval(-1, 1);
	m_plot->setShowXAxisLabels(true);
	m_plot->setShowYAxisLabels(true);
	m_plot->showAxisLabels();
	// Wheel zoom-out may go past the data range.
	m_plot->navigator()->setBounded(false);
	applyXAxis();

	const QList<Channel *> elems = m_acq->channels();
	for(int c = 0; c < elems.size(); ++c) {
		QPen pen(QColor(StyleHelper::getChannelColor(c)), 1);
		auto *ch = new PlotChannel(displayName(elems[c]->id()), pen, m_plot->xAxis(), m_plot->yAxis(), m_plot);
		m_plot->addPlotChannel(ch);
		ch->enable();
		m_plotChannels.insert(elems[c]->id(), ch);
	}
	// Built after the channels; it follows channels added later as well, and hides the hidden ones.
	m_legend = new PlotLegend(m_plot, m_plot);
	placeLegend();
	m_legend->setVisible(!elems.isEmpty());
	m_plot->replot();

	buildDataTable();
	// Plot over the acquired buffer, as in the Raw Generator.
	auto *central = new QSplitter(Qt::Vertical, this);
	central->setObjectName("rawAcquisitionSplitter");
	central->setChildrenCollapsible(true);
	central->addWidget(m_plot);
	central->addWidget(m_dataTable);
	central->setStretchFactor(0, 1);
	central->setStretchFactor(1, 1);
	m_sides->setCentralWidget(central);
}

void RawAcquisitionView::buildDataTable()
{
	QStringList names;
	for(Channel *el : m_acq->channels()) {
		names.append(displayName(el->id()));
	}
	m_dataModel = new SampleTableModel(names, 0, this);
	m_dataModel->setEditable(false);
	m_dataTable = new QTableView(this);
	m_dataTable->setObjectName("rawAcquisitionTable");
	m_dataTable->setModel(m_dataModel);
	m_dataTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	m_dataTable->verticalHeader()->setDefaultSectionSize(22);
	m_dataTable->setSelectionMode(QAbstractItemView::ContiguousSelection);
	// A header click selects the whole row / column (for Ctrl+C).
	m_dataTable->horizontalHeader()->setSectionsClickable(true);
	m_dataTable->verticalHeader()->setSectionsClickable(true);
	m_dataTable->setToolTip("The last buffer (raw codes); Ctrl+C copies the selection");
	Style::setStyle(m_dataTable, style::properties::widget::tableViewWidget);
	// Scroll bars that stay grabbable on long tables.
	Style::setStyle(m_dataTable->verticalScrollBar(), style::properties::dcdebugger::grabScrollBar);
	Style::setStyle(m_dataTable->horizontalScrollBar(), style::properties::dcdebugger::grabScrollBar);
	fitRowHeader();
	connect(m_dataModel, &SampleTableModel::modelReset, this, &RawAcquisitionView::fitRowHeader);
	auto *copy = new QShortcut(QKeySequence::Copy, m_dataTable);
	copy->setContext(Qt::WidgetWithChildrenShortcut);
	connect(copy, &QShortcut::activated, this, &RawAcquisitionView::copySelection);
}

void RawAcquisitionView::updateDataTable()
{
	const QList<Channel *> elems = m_acq->channels();
	QVector<QVector<double>> columns(elems.size());
	for(int e = 0; e < elems.size(); ++e) {
		const QString id = elems[e]->id();
		const int c = m_hasFrame ? m_frame.ids.indexOf(id) : -1;
		QCheckBox *box = m_channelBoxes.value(id);
		const bool shown = c >= 0 && c < m_frame.raw.size() && box && box->isChecked();
		if(shown) {
			columns[e] = m_frame.raw[c];
		}
		m_dataTable->setColumnHidden(e, !shown);
	}
	m_dataModel->setColumns(columns);
}

void RawAcquisitionView::fitRowHeader()
{
	QHeaderView *header = m_dataTable->verticalHeader();
	const int last = std::max(0, m_dataModel->rowCount() - 1);
	const int digits = int(QString::number(last).size());
	// The widest digit string of that length (bold, as a style may draw the sections), plus the
	// section padding.
	QFont font = header->font();
	font.setBold(true);
	const int text = QFontMetrics(font).horizontalAdvance(QString(digits, '0'));
	header->setFixedWidth(text + 2 * 8 + 4);
}

void RawAcquisitionView::copySelection()
{
	// Contiguous selection: one range; hidden channels are left out.
	const QItemSelection sel = m_dataTable->selectionModel()->selection();
	if(sel.isEmpty()) {
		return;
	}
	const QItemSelectionRange &r = sel.first();
	QString out;
	int columns = 0;
	for(int row = r.top(); row <= r.bottom(); ++row) {
		QStringList cells;
		for(int col = r.left(); col <= r.right(); ++col) {
			if(!m_dataTable->isColumnHidden(col)) {
				cells.append(m_dataModel->text(row, col));
			}
		}
		columns = int(cells.size());
		out += cells.join('\t') + '\n';
	}
	QApplication::clipboard()->setText(out);
	setStatus(QStringLiteral("Copied %1 row(s) × %2 column(s)").arg(r.height()).arg(columns));
}

void RawAcquisitionView::placeLegend()
{
	// PlotLegend keeps its overlay private: it is the HoverWidget it added to the plot. Top right,
	// half transparent so the curves under it stay visible.
	for(HoverWidget *hover : m_plot->findChildren<HoverWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
		if(!hover->findChild<QLabel *>()) {
			continue; // not the legend (its panel holds the channel names)
		}
		hover->setAnchorPos(HoverPosition::HP_TOPRIGHT);
		hover->setContentPos(HoverPosition::HP_BOTTOMLEFT);
		hover->setAnchorOffset(QPoint(-10, 10));
		auto *opacity = new QGraphicsOpacityEffect(hover);
		opacity->setOpacity(0.5);
		hover->setGraphicsEffect(opacity);
	}
}

void RawAcquisitionView::applyXAxis()
{
	// Fixed: one buffer spans the axis, sample 0 to Samples.
	m_plot->xAxis()->setInterval(0, double(m_acq->samples()));
}

QString RawAcquisitionView::displayName(const QString &id) const { return streamChannelName(m_stream, id, false); }

void RawAcquisitionView::onFrame(const AcquiredFrame &frame)
{
	int total = 0;
	for(const QVector<double> &d : frame.raw) {
		total = std::max(total, int(d.size()));
	}
	if(total == 0) {
		return;
	}
	m_frame = frame;
	m_hasFrame = true;
	render();
	setStatus(QStringLiteral("Buffer %1 · %2 samples · %3 channel(s)")
			  .arg(m_buffers++)
			  .arg(total)
			  .arg(frame.ids.size()));
}

void RawAcquisitionView::render()
{
	if(!m_hasFrame) {
		m_plot->replot();
		return;
	}
	updateDataTable();
	double ylo = std::numeric_limits<double>::max();
	double yhi = std::numeric_limits<double>::lowest();
	for(auto it = m_plotChannels.cbegin(); it != m_plotChannels.cend(); ++it) {
		const int c = m_frame.ids.indexOf(it.key());
		if(c < 0 || c >= m_frame.raw.size()) {
			it.value()->curve()->setSamples(QVector<QPointF>());
			continue;
		}
		const QVector<double> &d = m_frame.raw[c];
		const bool shown = it.value()->isEnabled();
		QVector<float> xf(d.size());
		QVector<float> yf(d.size());
		for(int i = 0; i < d.size(); ++i) {
			xf[i] = float(i);
			yf[i] = float(d[i]);
			if(shown) { // autoscale follows what is shown
				ylo = std::min(ylo, d[i]);
				yhi = std::max(yhi, d[i]);
			}
		}
		it.value()->setSamples(xf.data(), yf.data(), size_t(d.size()), true);
	}
	// While zoomed / panned the axes are the user's; right click (undo) gives them back.
	if(!m_plot->navigator()->isZoomed()) {
		applyXAxis();
		if(m_yAutoscale->onOffswitch()->isChecked() && ylo <= yhi) {
			const double span = yhi > ylo ? yhi - ylo : std::max(1.0, std::abs(yhi));
			m_plot->yAxis()->setInterval(ylo - span * 0.1, yhi + span * 0.1);
		}
	}
	m_plot->replot();
}

QString RawAcquisitionView::csvData() const
{
	if(!m_hasFrame) {
		return {};
	}
	QString csv = QStringLiteral("sample");
	QList<int> cols;
	for(Channel *ch : m_acq->channels()) {
		const int c = m_frame.ids.indexOf(ch->id());
		if(c >= 0 && c < m_frame.raw.size()) {
			csv += "," + displayName(ch->id());
			cols.append(c);
		}
	}
	if(cols.isEmpty()) {
		return {};
	}
	csv += "\n";
	int rows = 0;
	for(int c : std::as_const(cols)) {
		rows = std::max(rows, int(m_frame.raw[c].size()));
	}
	for(int i = 0; i < rows; ++i) {
		csv += QString::number(i);
		for(int c : std::as_const(cols)) {
			const QVector<double> &d = m_frame.raw[c];
			csv += "," + (i < d.size() ? QString::number(d[i], 'g', 12) : QString());
		}
		csv += "\n";
	}
	return csv;
}

void RawAcquisitionView::exportData()
{
	const QString csv = csvData();
	if(csv.isEmpty()) {
		setStatus("Nothing to export: acquire a buffer first", true);
		return;
	}
	if(FileManagerHelper::saveDataToFile(this, csv, "Export plot data")) {
		setStatus("Exported " + QString::number(csv.count('\n') - 1) + " rows");
	}
}

void RawAcquisitionView::onRunningChanged(bool running)
{
	if(!running) {
		// Not signal-blocked: the buttons switch their text back on toggled.
		m_runBtn->setChecked(false);
		m_singleBtn->setChecked(false);
		m_runBtn->setEnabled(true);
		m_singleBtn->setEnabled(true);
	} else {
		setStatus("Running");
	}
}

void RawAcquisitionView::setStatus(const QString &text, bool error)
{
	m_status->setText(text);
	Style::setStyle(m_status, style::properties::label::warning, error);
	Style::setStyle(m_status, style::properties::label::subtle, !error);
}

#include "moc_rawacquisitionview.cpp"
