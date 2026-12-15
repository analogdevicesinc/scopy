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

#ifndef PLOTMARKERCONTROLLER_H
#define PLOTMARKERCONTROLLER_H

#include <scopy-gui_export.h>
#include "plot_utils.hpp"
#include "plotaxishandle.h"
#include "qboxlayout.h"
#include <QLabel>
#include "qwidget.h"
#include "utils.h"
#include <QObject>
#include <QScrollArea>
#include <QwtPlotMarker>
#include <QwtSymbol>

namespace scopy {

class PlotComponentChannel;
class MarkerLabel;
class SCOPY_GUI_EXPORT PlotMarkerController : public QObject
{
	Q_OBJECT
public:
	typedef enum
	{
		MC_NONE,
		MC_PEAK,
		MC_MANUAL,
		MC_HARMONICS,
		MC_IMAGE
	} MarkerTypes;

	typedef struct
	{
		double x;
		double y;
		int idx;
	} PeakInfo;

	typedef struct
	{
		QString name;
		QwtPlotMarker *marker;
		PeakInfo peak;
	} MarkerInfo;

	PlotMarkerController(PlotComponentChannel *ch, QObject *parent);
	PlotMarkerController(QObject *parent);
	~PlotMarkerController();

	void init();
	bool enabled() const;
	void setEnabled(bool newEnabled);
	virtual void attachMarkersToPlot() = 0;
	const QList<MarkerInfo> &markerInfo() const;

	PlotComponentChannel *ch() const;
	void setCh(PlotComponentChannel *newCh);

public Q_SLOTS:
	void setNrOfMarkers(int);
	void setMarkerType(PlotMarkerController::MarkerTypes);
	void computeMarkers();
	void setAxes(QwtAxisId x, QwtAxisId y);
	void setPlot(QwtPlot *);
	void setComplex(bool b);
	void setManualHandleVisible(bool b);
	void setManualMarkerFrequency(int idx, double freq);

Q_SIGNALS:
	void markerInfoUpdated();
	void markerEnabled(bool b);

protected:
	virtual int findPeakNearIdx(int idx, int range) = 0;
	virtual void computeImageMarkers() = 0;
	virtual void computeHarmonicMarkers() = 0;
	virtual void computePeaks() = 0;
	virtual void initManualMarkers() = 0;
	// The curve's value under a manual marker. The default reads the PlotComponentChannel
	// this controller was built on; a controller built without one overrides it.
	virtual double valueAt(double x);

	QwtPlot *m_plot;
	QwtAxisId m_xAxis;
	QwtAxisId m_yAxis;
	bool m_complex;
	int m_nrOfMarkers;

	QList<QwtPlotMarker *> m_markers;
	QList<MarkerInfo> m_markerInfo;
	QList<PeakInfo> m_peakInfo;
	QList<PeakInfo> m_sortedPeakInfo;
	QList<PlotAxisHandle *> m_manualHandles;

	// Where manual marker i starts: its previous position, else the i-th highest peak, else spread over the view
	double manualMarkerStartX(int i);
	QString plotLabel(int i) const;

private:
	void rebuildMarkers();
	void cacheMarkerInfo();
	void updateHandlesVisible();
	void computePeakMarkers();
	void computeManualMarkers();

	bool m_enabled;
	bool m_handlesVisible;

	QList<double> m_markerCache;

	MarkerTypes m_markerType;

	PlotComponentChannel *m_ch{nullptr};
};

class SCOPY_GUI_EXPORT MarkerPanel : public QWidget
{
	Q_OBJECT;
	QWIDGET_PAINT_EVENT_HELPER;

public:
	MarkerPanel(QWidget *parent = nullptr);
	~MarkerPanel();
public Q_SLOTS:
	void newChannel(QString name, QPen c);
	void deleteChannel(QString name);
	void updateChannel(QString, QList<PlotMarkerController::MarkerInfo>);
	int markerCount();
	void setYUnit(const QString &unit);
	// Shows every marker after the first relative to the first one
	void setDelta(bool delta);

private:
	QScrollArea *m_scrollArea;
	QWidget *m_panel;
	QHBoxLayout *m_panelLayout;
	QMap<QString, MarkerLabel *> m_map;
	QString m_yUnit{"dBFS"};
	bool m_delta{false};
};

class SCOPY_GUI_EXPORT MarkerLabel : public QWidget
{
	Q_OBJECT;
	QWIDGET_PAINT_EVENT_HELPER;

public:
	MarkerLabel(QString name, QPen c, QWidget *parent = nullptr);
	~MarkerLabel();
	QString name();
	void updateInfo(const QList<PlotMarkerController::MarkerInfo> &m, const QString &yUnit, bool delta);

private:
	QString m_name;
	QLabel *m_txt;
	MetricPrefixFormatter *m_mpf;
};
} // namespace scopy

#endif // PLOTMARKERCONTROLLER_H
