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

#include "plotmarkercontroller.h"
#include <plotcomponent.h>
#include <style.h>
#include <qwt_text.h>
#include <QScrollBar>

using namespace scopy;

PlotMarkerController::PlotMarkerController(PlotComponentChannel *ch, QObject *parent)
	: QObject(parent)
	, m_ch(ch)
	, m_plot(nullptr)
	, m_xAxis(QwtAxis::XBottom)
	, m_yAxis(QwtAxis::YLeft)
{
	init();
}

PlotMarkerController::PlotMarkerController(QObject *parent)
	: QObject(parent)
	, m_plot(nullptr)
	, m_xAxis(QwtAxis::XBottom)
	, m_yAxis(QwtAxis::YLeft)
{
	init();
}

void PlotMarkerController::init()
{
	m_enabled = false;
	m_complex = false;
	m_handlesVisible = true;
	m_markerType = MC_NONE;
	m_nrOfMarkers = 5;
}

PlotMarkerController::~PlotMarkerController() {}

void PlotMarkerController::setNrOfMarkers(int n)
{
	m_nrOfMarkers = n;
	rebuildMarkers();
}

void PlotMarkerController::rebuildMarkers()
{
	cacheMarkerInfo();
	qDeleteAll(m_manualHandles);
	m_manualHandles.clear();
	qDeleteAll(m_markers);
	m_markers.clear();
	if(m_markerType == MC_NONE) {
		return;
	}

	const int count = m_markerType == MC_IMAGE ? 3 : m_nrOfMarkers;
	for(int i = 0; i < count; i++) {
		QwtPlotMarker *marker = new QwtPlotMarker();
		marker->setSymbol(new QwtSymbol(QwtSymbol::Ellipse, Style::getColor(json::theme::content_error),
						QPen(Style::getColor(json::theme::background_plot), 2, Qt::SolidLine),
						QSize(5, 5)));
		marker->setXAxis(m_xAxis);
		marker->setYAxis(m_yAxis);
		marker->attach(m_plot);
		marker->setVisible(m_enabled);
		m_markers.append(marker);
	}

	if(m_markerType == MC_MANUAL) {
		computePeaks();
		initManualMarkers();
		updateHandlesVisible();
	}
}

void PlotMarkerController::setMarkerType(MarkerTypes v)
{
	m_markerType = v;
	rebuildMarkers();

	Q_EMIT markerEnabled(m_enabled && m_markerType != MC_NONE);
	computeMarkers();
}

void PlotMarkerController::setManualMarkerFrequency(int idx, double freq)
{

	if(idx > m_markerInfo.count() - 1)
		return;
	m_markerInfo[idx].peak.x = freq;
}

QString PlotMarkerController::plotLabel(int i) const
{
	const bool onHandle = i < m_manualHandles.size() && !m_manualHandles[i]->handle()->isHidden();
	return onHandle ? QString() : m_markerInfo[i].name;
}

void PlotMarkerController::setManualHandleVisible(bool b)
{
	m_handlesVisible = b;
	updateHandlesVisible();
}

void PlotMarkerController::updateHandlesVisible()
{
	for(PlotAxisHandle *handle : std::as_const(m_manualHandles)) {
		handle->handle()->setVisible(m_enabled && m_handlesVisible);
		handle->handle()->raise();
	}
}

void PlotMarkerController::computeManualMarkers()
{
	for(int i = 0; i < m_nrOfMarkers; i++) {
		m_markerInfo[i].peak.y = valueAt(m_markerInfo[i].peak.x);
	}
}

double PlotMarkerController::valueAt(double x) { return m_ch ? m_ch->plotChannel()->getValueAt(x) : 0.0; }

const QList<PlotMarkerController::MarkerInfo> &PlotMarkerController::markerInfo() const { return m_markerInfo; }

void PlotMarkerController::computeMarkers()
{
	if(!m_enabled || m_markerType == MC_NONE || !m_plot)
		return;

	if(m_markerType == MC_PEAK) {
		computePeaks();
		computePeakMarkers();
	}

	if(m_markerType == MC_HARMONICS) {
		computePeaks();
		computeHarmonicMarkers();
	}

	if(m_markerType == MC_MANUAL) {
		computeManualMarkers();
	}

	if(m_markerType == MC_IMAGE) {
		computePeaks();
		computeImageMarkers();
	}

	// A type can fill fewer markers than it has, e.g. harmonics past Nyquist
	for(QwtPlotMarker *marker : std::as_const(m_markers)) {
		marker->setVisible(false);
	}
	for(const MarkerInfo &mi : std::as_const(m_markerInfo)) {
		mi.marker->setVisible(true);
	}
	attachMarkersToPlot();
	Q_EMIT markerInfoUpdated();
	m_plot->replot();
}

void PlotMarkerController::setAxes(QwtAxisId x, QwtAxisId y)
{
	m_xAxis = x;
	m_yAxis = y;
	rebuildMarkers();
	computeMarkers();
}

void PlotMarkerController::setPlot(QwtPlot *p)
{
	m_plot = p;
	rebuildMarkers();
	computeMarkers();
}

void PlotMarkerController::setComplex(bool b) { m_complex = b; }

void PlotMarkerController::computePeakMarkers()
{
	m_markerInfo.clear();
	for(int i = 0; i < m_markers.count() && i < m_sortedPeakInfo.count(); i++) {
		MarkerInfo mi = {.name = QString("P") + QString::number(i + 1),
				 .marker = m_markers[i],
				 .peak = m_sortedPeakInfo[i]};
		m_markerInfo.append(mi);
	}
}

// Keeps the marker positions across a rebuild, so manual markers start where the previous ones were
void PlotMarkerController::cacheMarkerInfo()
{
	if(m_markerInfo.isEmpty()) {
		return;
	}
	m_markerCache.clear();
	for(const auto &mi : std::as_const(m_markerInfo)) {
		m_markerCache.push_back(mi.peak.x);
	}
	m_markerInfo.clear();
}

double PlotMarkerController::manualMarkerStartX(int i)
{
	if(!m_markerCache.isEmpty()) {
		return m_markerCache.takeFirst();
	}
	if(i < m_sortedPeakInfo.size()) {
		return m_sortedPeakInfo[i].x;
	}
	if(!m_plot) {
		return 0;
	}
	const QwtInterval view = m_plot->axisInterval(m_xAxis);
	return view.minValue() + view.width() * (i + 1) / (m_nrOfMarkers + 1);
}

PlotComponentChannel *PlotMarkerController::ch() const { return m_ch; }

void PlotMarkerController::setCh(PlotComponentChannel *newCh) { m_ch = newCh; }

bool PlotMarkerController::enabled() const { return m_enabled; }

void PlotMarkerController::setEnabled(bool newEnabled)
{
	m_enabled = newEnabled;
	for(QwtPlotMarker *marker : std::as_const(m_markers)) {
		marker->setVisible(m_enabled);
	}
	updateHandlesVisible();
	Q_EMIT markerEnabled(newEnabled && m_markerType != MC_NONE);
}

MarkerPanel::MarkerPanel(QWidget *parent)
	: QWidget(parent)
{
	QVBoxLayout *outerLay = new QVBoxLayout(this);
	outerLay->setContentsMargins(0, 0, 0, 0);
	outerLay->setSpacing(0);
	setLayout(outerLay);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);

	m_scrollArea = new QScrollArea(this);
	m_scrollArea->setWidgetResizable(true);
	m_scrollArea->setFrameShape(QFrame::NoFrame);
	m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

	m_panel = new QWidget(m_scrollArea);
	m_panelLayout = new QHBoxLayout(m_panel);
	m_panelLayout->setAlignment(Qt::AlignLeft);
	m_panelLayout->setSpacing(0);
	m_panelLayout->setContentsMargins(0, 0, 0, 0);
	m_panel->setLayout(m_panelLayout);

	m_scrollArea->setWidget(m_panel);
	outerLay->addWidget(m_scrollArea);
}

MarkerPanel::~MarkerPanel() {}

void MarkerPanel::newChannel(QString name, QPen c)
{
	if(m_map.contains(name)) {
		deleteChannel(name);
	}
	MarkerLabel *w = new MarkerLabel(name, c, m_panel);
	m_panelLayout->addWidget(w);
	m_map[name] = w;
}

void MarkerPanel::deleteChannel(QString name)
{
	if(!m_map.contains(name))
		return;
	MarkerLabel *w = m_map[name];
	m_panelLayout->removeWidget(w);
	delete w;
	m_map.remove(name);
}

void MarkerPanel::updateChannel(QString name, QList<PlotMarkerController::MarkerInfo> mi)
{
	MarkerLabel *label = m_map.value(name);
	if(!label)
		return;

	label->updateInfo(mi, m_yUnit, m_delta);
	setFixedHeight(m_panel->sizeHint().height() + m_scrollArea->horizontalScrollBar()->sizeHint().height());
}

int MarkerPanel::markerCount() { return m_map.count(); }

void MarkerPanel::setYUnit(const QString &unit) { m_yUnit = unit; }

void MarkerPanel::setDelta(bool delta) { m_delta = delta; }

MarkerLabel::MarkerLabel(QString name, QPen c, QWidget *parent)
	: QWidget(parent)
	, m_name(name)
{
	QVBoxLayout *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 10, 0);
	m_txt = new QLabel(this);
	m_txt->setTextFormat(Qt::RichText);
	m_txt->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	m_txt->setStyleSheet(QString("color: %1").arg(c.color().name()));
	lay->addWidget(m_txt);
	m_mpf = new MetricPrefixFormatter(this);
	m_mpf->setTrimZeroes(true);
	m_mpf->setTwoDecimalMode(false);
	updateInfo({}, {}, false);
}

MarkerLabel::~MarkerLabel() {}

QString MarkerLabel::name() { return m_name; }

void MarkerLabel::updateInfo(const QList<PlotMarkerController::MarkerInfo> &markers, const QString &yUnit, bool delta)
{
	// dB is a ratio: an SI prefix on it would be wrong
	const bool db = yUnit.startsWith("dB");
	const char *row = "<tr><td>%1</td><td align=right>&nbsp;&nbsp;%2</td><td align=right>&nbsp;&nbsp;%3</td></tr>";
	QString rows;
	for(int i = 0; i < markers.size(); i++) {
		const PlotMarkerController::MarkerInfo &m = markers[i];
		const bool relative = delta && i > 0;
		const double x = relative ? m.peak.x - markers[0].peak.x : m.peak.x;
		const double y = relative ? m.peak.y - markers[0].peak.y : m.peak.y;
		const QString unit = relative && db ? QStringLiteral("dB") : yUnit;
		const QString value = db ? QLocale().toString(y, 'f', 2) + " " + unit : m_mpf->format(y, unit, 2);
		const QString name = (relative ? QStringLiteral("Δ") : QString()) + m.name;
		rows += QString(row).arg(name, m_mpf->format(x, "Hz", 3), value);
	}
	m_txt->setText(QString("<b>%1</b><table cellspacing=0>%2</table>").arg(m_name, rows));
}

#include "moc_plotmarkercontroller.cpp"
