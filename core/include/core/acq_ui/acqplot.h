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

#ifndef ACQPLOT_H
#define ACQPLOT_H

#include "scopy-core_export.h"

#include "acqplotkind.h"

#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QVector>

class QLabel;
class QWidget;

namespace scopy {
class CursorController;
class CursorSettings;
class InstrumentTemplate;
class MenuSectionCollapseWidget;
class PlotAxis;
class PlotChannel;
class PlotLegend;
class PlotWidget;
class TimeSamplingInfo;

namespace adc {

class AcqBufferBand;
class AcqChannel;

// One plot in the manager's dock area: a plot widget and the axes its channels draw
// against.
//
// A QObject rather than a QWidget — the PlotWidget goes straight into the dock the
// manager wraps it in, so a wrapper widget here would add a layout level for nothing.
//
// ONE AXIS PER SOURCE, NOT PER CHANNEL. An axis is identified by (QwtAxis position,
// stream), so every channel reading one stream on one side shares a scale. Axes are
// created on first use and never destroyed: Qwt has no axis removal path.
class SCOPY_CORE_EXPORT AcqPlot : public QObject
{
	Q_OBJECT
public:
	// The rows createViewSection() builds.
	enum ViewOption
	{
		ViewLabels = 0x01,
		ViewLegend = 0x02,
		ViewGrid = 0x04,
		ViewGraticule = 0x08,
		ViewBuffers = 0x10,
		ViewAll = 0x1f,
	};
	Q_DECLARE_FLAGS(ViewOptions, ViewOption)

	// The widget comes from createPlotWidget(), which always builds one. `axisPositionPref`
	// is a PlotLabelPositionPreference prefix; empty keeps the axes at bottom/left.
	AcqPlot(const QString &name, AcqPlotKind kind, quint32 uuid, QWidget *parent = nullptr,
		const QString &axisPositionPref = QString());
	~AcqPlot() override;

	// Null once the widget has been destroyed — the plot and its widget are siblings
	// under different parents, so always check before use.
	scopy::PlotWidget *plot() const;
	AcqPlotKind kind() const { return m_kind; }
	quint32 uuid() const { return m_uuid; }
	// Keys this plot's rail row and menu page. "acqplot:<uuid>".
	QString menuId() const;
	QString name() const { return m_name; }
	void setName(const QString &n);

	// The channels drawn here. The manager owns the AcqChannel objects; this list
	// exists so per-plot limits and iteration do not have to filter the manager's.
	QList<AcqChannel *> channels() const { return m_channels; }
	void addChannelRef(AcqChannel *ch);
	void removeChannelRef(AcqChannel *ch);

	// False for a kind whose widget owns its own axes (a waterfall), in which case a
	// channel here must not take a pooled pair.
	bool supportsPerChannelAxes() const;

	// --- axes by source ---

	// The axis at `position` for `sourceId` (AcqAxis::Source::id()), created hidden on first
	// ask and returned to every later caller naming the same pair. Borrowed — owned by this
	// plot, never deleted by the caller. Null if this plot has no widget.
	scopy::PlotAxis *axisForSource(int position, const QString &sourceId);

	// The one axis hosting fixed-height items (digital tracks, annotation bands) on
	// this plot. Created on first use, interval [0,1], invisible: items place
	// themselves in canvas pixels off their own handle, so the axis exists only to host
	// handles and items.
	//
	// Deliberately NOT part of the pool: it is shared by every logic track here, so it
	// is created once and never released.
	scopy::PlotAxis *digitalAxis();

	// Next free vertical slot for a fixed-height item, in digitalAxis scale coords.
	// Walks down in 26 px steps (24 px band + 2 px gap) — the pitch DigitalCurveItem
	// and AnnotationCurve both render at.
	double nextDigitalSlot();

	// --- per-plot view options ---

	// The axis scale labels. One toggle for both sides: PlotWidget stores an X and a Y
	// flag separately but its showAxisLabels()/hideAxisLabels() act on both at once, and
	// every caller in the repo moves them together.
	//
	// Re-applied on channel selection as well as on toggle, because PlotWidget shows the
	// *selected* channel's pair and selectChannel() calls showAxisLabels() itself — so
	// without a stored flag here a selection would resurrect labels the reader turned off.
	bool showLabels() const { return m_showLabels; }
	void setShowLabels(bool on);

	// The floating channel legend. Created on first use: it is a HoverWidget overlay on
	// the canvas, so a plot nobody asks a legend for pays nothing. It tracks the plot's
	// addedChannel/removedChannel signals itself, so it needs no per-channel wiring here.
	bool showLegend() const { return m_showLegend; }
	void setShowLegend(bool on);

	// Held by the widget's PlotScales, which start from the global show_grid /
	// show_graticule preferences and follow them.
	bool showGrid() const;
	void setShowGrid(bool on);
	bool showGraticule() const;
	void setShowGraticule(bool on);

	// This plot's own cursors, and the settings page that drives them. Created together
	// on first use, because CursorController installs four draggable handles and a
	// readout overlay whether or not they are visible.
	//
	// One controller per plot rather than one per instrument: PlotCursors binds its
	// handles to one canvas in its constructor and has no retarget path, which is why the
	// old manager-wide cursors() could only ever serve the first plot.
	//
	// Both are children of this object, so they die with the plot. Null only if this plot
	// has no widget.
	scopy::CursorController *cursors();
	// The CursorSettings page for those cursors, parented to `parent` on first call.
	// Null for a plot with no widget.
	scopy::CursorSettings *cursorSettings(QWidget *parent = nullptr);
	bool showCursors() const { return m_showCursors; }
	void setShowCursors(bool on);

	// Buffer markers, for a window wider than one acquired buffer: a dashed line at each
	// boundary and a strip of numbered blocks, one per buffer, along the bottom. Drawn for
	// one channel only — buffer sizes differ between sources — the selected curve or logic
	// track, else the first enabled one.
	bool showBufferStarts() const { return m_showBufferStarts; }
	void setShowBufferStarts(bool on);
	// Whether `ch` is the channel to report this frame's edges.
	bool wantsBufferEdges(const AcqChannel *ch) const;
	// N buffers as N+1 edges in the channel's X units, oldest first; empty clears. Taken
	// only from the source, so a sibling cannot overwrite it — except that the last
	// source may always clear, which is how its markers leave with it.
	void setBufferEdges(const AcqChannel *from, const QVector<double> &edges);
	// What is drawn now; empty while nothing is.
	QVector<double> bufferEdges() const;

	// The top-right summary of the acquisition; a rate of 0 is left out as unknown.
	void setAcqInfo(int samples, double sampleRate, bool running);
	// The wall-clock time of the newest acquisition, under the status; call once per new one.
	void stampAcquisition();
	void setShowTimestamp(bool on);
	bool showTimestamp() const { return m_showTimestamp; }
	// A trigger state under the status; empty hides it.
	void setTriggerStatus(const QString &status);

	// A VIEW menu section with one switch per row in `rows`, bound both ways to the
	// toggles above. Any tool showing this plot can put it on a menu page.
	MenuSectionCollapseWidget *createViewSection(InstrumentTemplate *shell, ViewOptions rows = ViewAll,
						     QWidget *parent = nullptr);
	// A CURSORS menu section: the show switch, with the cursor controls under it.
	MenuSectionCollapseWidget *createCursorSection(InstrumentTemplate *shell, QWidget *parent = nullptr);

public Q_SLOTS:
	void replot();

Q_SIGNALS:
	void nameChanged(QString name);
	void channelsChanged();
	// So a settings page built before the toggle changed elsewhere can follow it.
	void showLabelsChanged(bool on);
	void showLegendChanged(bool on);
	void showGridChanged(bool on);
	void showGraticuleChanged(bool on);
	void showCursorsChanged(bool on);
	void showBufferStartsChanged(bool on);

private:
	QPointer<scopy::PlotWidget> m_plot;
	const AcqPlotKind m_kind;
	const quint32 m_uuid;
	QString m_name;

	// Vertical stacking pitch in canvas pixels: 24 px band + 2 px gap. Kept in sync with
	// DigitalCurveItem/AnnotationCurve visuals.
	const double m_kSlotPitchPx;

	// Headroom above the first band, as a fraction of the axis span.
	const double m_kTopMargin;

	QList<AcqChannel *> m_channels; // not owned — the manager owns them

	// Only grows; see the class comment for why nothing is deleted.
	QMap<QPair<int, QString>, scopy::PlotAxis *> m_sourceAxes;

	// Parented to this, so Qt frees the QObject — which is as much as is safe.
	scopy::PlotAxis *m_digitalAxis{nullptr};
	double m_nextSlot{0.0};
	bool m_slotInit{false};

	// View options. Labels start on, matching what PlotWidget's own subclasses do in
	// their constructors; the other two start off — a plot that opens with a legend over
	// it and four cursors on it is not what anyone wants.
	bool m_showLabels{true};
	bool m_showLegend{false};
	bool m_showCursors{false};
	bool m_showBufferStarts{false};

	// All created on demand and parented to this object. QPointer because the legend is
	// also a child of the plot widget, which can be destroyed first.
	QPointer<scopy::PlotLegend> m_legend;
	QPointer<scopy::CursorController> m_cursors;
	QPointer<scopy::CursorSettings> m_cursorSettings;
	// Attached to the plot on first use; the plot deletes it if it goes first.
	AcqBufferBand *m_bufferBand{nullptr};
	const AcqChannel *m_bufferFrom{nullptr};
	// Owned by the plot widget's PlotInfo.
	scopy::TimeSamplingInfo *m_samplingInfo{nullptr};
	QLabel *m_statusInfo{nullptr};
	QLabel *m_triggerInfo{nullptr};
	QLabel *m_timestampInfo{nullptr};
	bool m_showTimestamp{true};
};

} // namespace adc
} // namespace scopy

Q_DECLARE_OPERATORS_FOR_FLAGS(scopy::adc::AcqPlot::ViewOptions)

#endif // ACQPLOT_H
