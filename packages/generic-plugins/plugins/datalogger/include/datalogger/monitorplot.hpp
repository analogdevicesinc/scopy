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

#ifndef MONITORPLOT_H
#define MONITORPLOT_H

#include <QWidget>
#include <QMap>
#include <plotwidget.h>
#include <plotaxis.h>
#include <datamonitor/datamonitormodel.hpp>
#include <QwtDateScaleDraw>
#include <QwtDateScaleEngine>
#include <QTimer>
#include <QLabel>
#include <qwt_text.h>
#include <plotbufferpreviewer.h>
#include <plotcomponent.h>
#include "scopy-datalogger_export.h"
#include <gui/docking/dockwrapperinterface.h>
#include <gui/docking/dockableareainterface.h>

namespace scopy {

class TimePlotInfo;
namespace datamonitor {

class MonitorPlotCurve;

// QwtDateScaleDraw that renders values relative to a time reference. Non-realtime mode needs
// elapsed-since-start labels; shifting the value keeps the resulting QDateTime valid, unlike
// abusing setUtcOffset() with a multi-billion-second offset (rejected by Qt6's +-14h offset limit).
class TimeScaleDraw : public QwtDateScaleDraw
{
public:
	explicit TimeScaleDraw(Qt::TimeSpec spec = Qt::UTC)
		: QwtDateScaleDraw(spec)
	{}
	void setTimeReference(double referenceMs)
	{
		if(!qFuzzyCompare(m_reference + 1.0, referenceMs + 1.0)) {
			m_reference = referenceMs;
			invalidateCache();
		}
	}
	QwtText label(double value) const override { return QwtDateScaleDraw::label(value - m_reference); }

private:
	double m_reference = 0.0;
};

// Labels drawn inside the canvas go through the PlotAxis formatter, not the QwtPlot scale draw.
class TimeFormatter : public MetricPrefixFormatter
{
public:
	using MetricPrefixFormatter::MetricPrefixFormatter;
	void setScaleDraw(TimeScaleDraw *draw) { m_draw = draw; }
	QString format(double value, QString unitType, int precision) const override
	{
		return m_draw ? m_draw->label(value).text() : MetricPrefixFormatter::format(value, unitType, precision);
	}

private:
	TimeScaleDraw *m_draw = nullptr;
};

class SCOPY_DATALOGGER_EXPORT MonitorPlot : public PlotComponent
{
	friend class DataMonitorStyleHelper;
	Q_OBJECT
public:
	explicit MonitorPlot(QString name, uint32_t uuid, QWidget *parent = nullptr);

	PlotWidget *plot() const;
	void addMonitor(DataMonitorModel *dataMonitorModel);
	void removeMonitor(QString monitorName);
	void toggleMonitor(bool toggled, QString monitorName);
	bool hasMonitor(QString title);

	void updateXAxisIntervalMin(double min);
	void updateXAxisIntervalMax(double max);
	void updateYAxisIntervalMin(double min);
	void updateYAxisIntervalMax(double max);
	double getYAxisIntervalMin();
	double getYAxisIntervalMax();

	void setIsRealTime(bool newIsRealTime);

	void setStartTime();

	void updatePlotStartingPoint(double time, double delta);

	void toggleBufferPreview(bool toggled);
	void updateBufferPreviewer(double time);

	PlotBufferPreviewer *bufferPreviewer() const;

Q_SIGNALS:
	void monitorCurveAdded(PlotChannel *c);
	void monitorCurveRemoved(PlotChannel *c);
	void bufferPreviewerToggled(bool toggled);

private:
	QVBoxLayout *layout;
	QString dateTimeFormat;
	PlotWidget *m_plot;
	PlotBufferPreviewer *m_bufferPreviewer = nullptr;
	TimeScaleDraw *m_scaleDraw;
	TimeFormatter *m_timeFormatter;
	QMap<QString, MonitorPlotCurve *> *m_monitorCurves;
	bool m_firstMonitor = true;

	int m_currentCurveStyle = 0;
	double m_currentCurveThickness = 1;
	bool m_isRealTime = false;

	void generateBufferPreviewer();
	void setupXAxis();
	void genereateScaleDraw(QString format, double offset);
	QwtDateScaleEngine *scaleEngine;

	double m_startTime = 0;

	void updateAxisScaleDraw();
	void refreshXAxisInterval();
	double m_xAxisIntervalMin;
	double m_xAxisIntervalMax;

	QLabel *startTimeLabel;

	DockableAreaInterface *m_dockableArea;
	DockWrapperInterface *m_dockWidet;
	QWidget *m_monitorPlotWidget;
};
} // namespace datamonitor
} // namespace scopy
#endif // MONITORPLOT_H
