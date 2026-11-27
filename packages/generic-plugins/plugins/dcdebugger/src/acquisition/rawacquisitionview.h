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

#ifndef RAWACQUISITIONVIEW_H
#define RAWACQUISITIONVIEW_H

#include "scopy-dcdebugger_export.h"
#include "streamacquisition.h"

#include <QMap>
#include <QPointer>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QTableView;
class QVBoxLayout;

namespace scopy {
class MenuOnOffSwitch;
class PlotChannel;
class PlotLegend;
class PlotWidget;
class ToolTemplate;
namespace gui {
class MenuPlotAxisRangeControl;
class MenuSpinbox;
} // namespace gui
} // namespace scopy

namespace scopy::component {
class Attribute;
class InputStream;
} // namespace scopy::component

namespace scopy::dcdebugger {
class SampleTableModel;
class SideSplitter;

// Simplified Acquisition tab of an InputStream: the enabled member channels (checkboxes in the
// Acquisition section, in the color of their curves; all by default) are acquired and plotted as
// raw decoded integers against the sample index (0 .. Samples), with a legend, and listed in a
// table under the plot. Run / single (buffers counted from 0 since the last Run), samples, one sample rate
// applied to every member channel; Y axis autoscale or fixed range; CSV export.
// No view modes, triggers or measurements.
class SCOPY_DCDEBUGGER_EXPORT RawAcquisitionView : public QWidget
{
	Q_OBJECT
public:
	explicit RawAcquisitionView(component::InputStream *stream, QWidget *parent = nullptr);
	~RawAcquisitionView() override;

	StreamAcquisition *acquisition() const { return m_acq; }
	PlotWidget *plot() const { return m_plot; }
	// The acquired buffer as CSV (sample column, then one per channel); empty before a buffer.
	QString csvData() const;

private:
	QWidget *buildSettings(QWidget *parent);
	QWidget *buildAcquisitionSection(QWidget *parent);
	QWidget *buildYAxisSection(QWidget *parent);
	// One checkbox per member channel: it enables the channel in the stream.
	void buildChannels(QWidget *section, QVBoxLayout *lay);
	void applyChannelSelection();
	void buildPlot();
	void buildDataTable();
	// The last buffer in the table; channels not acquired (or disabled since) are hidden.
	void updateDataTable();
	void fitRowHeader();
	void copySelection();
	void placeLegend();
	void applyXAxis();
	void onFrame(const AcquiredFrame &frame);
	void render();
	void exportData();
	void onRunningChanged(bool running);
	void setStatus(const QString &text, bool error = false);
	QString displayName(const QString &id) const;

	QPointer<component::InputStream> m_stream;
	StreamAcquisition *m_acq;
	QList<component::Attribute *> m_sampleRateAttrs;

	ToolTemplate *m_tool;
	SideSplitter *m_sides;
	QPushButton *m_runBtn;
	QPushButton *m_singleBtn;
	QPushButton *m_exportBtn;
	QLabel *m_status;
	PlotWidget *m_plot = nullptr;
	PlotLegend *m_legend = nullptr;
	QMap<QString, PlotChannel *> m_plotChannels;
	QMap<QString, QCheckBox *> m_channelBoxes;
	QMap<QString, int> m_channelIndex;
	SampleTableModel *m_dataModel = nullptr;
	QTableView *m_dataTable = nullptr;
	gui::MenuSpinbox *m_samples = nullptr;
	MenuOnOffSwitch *m_yAutoscale = nullptr;
	gui::MenuPlotAxisRangeControl *m_yRangeCtrl = nullptr;

	AcquiredFrame m_frame;
	bool m_hasFrame = false;
	// Buffers since the last Run, from 0 (a Single keeps counting).
	quint64 m_buffers = 0;
};

} // namespace scopy::dcdebugger

#endif // RAWACQUISITIONVIEW_H
