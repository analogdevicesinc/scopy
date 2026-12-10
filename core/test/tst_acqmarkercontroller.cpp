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
#include <core/acq_engine/datastore.h>
#include <core/acq_ui/acqaxis.h>
#include <core/acq_ui/acqcurvechannel.h>
#include <core/acq_ui/acqmarkercontroller.h>
#include <core/acq_ui/acqplot.h>
#include <core/acq_ui/acqplotmanager.h>
#include <gui/instrumenttemplate.h>

#include <QLabel>
#include <QTest>
#include <QwtPlot>

#include <algorithm>
#include <memory>

using namespace scopy;
using namespace scopy::adc;
using scopy::acq::DataKey;
using Step = AcqMarkerController::PeakStep;

class TST_AcqMarkerController : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void manualMarkerStepsBetweenPeaks();
	void stepSkipsLowBumps();
	void manualHandlesFollowTypeAndEnable();
	void manualMarkersStartOnPeaksThenSpread();
	void peaksAreRankedByHeight();
	void harmonicsFollowTheFundamental();
	void harmonicsOfALowFundamentalSkipDc();
	void readoutKeepsDbWithoutPrefix();
};

namespace {
// A curve drawing y over x = 0, 1, 2... on a plot whose X view is the whole curve
struct Fixture
{
	explicit Fixture(const QVector<float> &y)
		: mgr(&store, nullptr, &shell)
	{
		QVector<float> x;
		for(int i = 0; i < y.size(); ++i) {
			x.append(i);
		}
		store.write(DataKey::raw("dev", "mag"), y);
		store.write(DataKey::raw("dev", "hz"), x);
		plot = mgr.addPlot("P", AcqPlotKind::Basic);
		curve = qobject_cast<AcqCurveChannel *>(mgr.addChannel(
			plot, scopy::acq::ReprKind::Curve, DataKey::raw("dev", "mag"), DataKey::raw("dev", "hz")));
		curve->xAxis()->setInterval(0, y.size() - 1);
		curve->pull(y.size());
		mc = std::make_unique<AcqMarkerController>(curve);
		mc->bind();
		mc->setEnabled(true);
	}
	QList<double> xs() const
	{
		QList<double> out;
		for(const auto &m : mc->markerInfo()) {
			out.append(m.peak.x);
		}
		return out;
	}
	QStringList names() const
	{
		QStringList out;
		for(const auto &m : mc->markerInfo()) {
			out.append(m.name);
		}
		return out;
	}

	scopy::acq::DataStore store;
	InstrumentTemplate shell;
	AcqPlotManager mgr;
	AcqPlot *plot{nullptr};
	AcqCurveChannel *curve{nullptr};
	std::unique_ptr<AcqMarkerController> mc;
};
} // namespace

void TST_AcqMarkerController::manualMarkerStepsBetweenPeaks()
{
	const QVector<float> y{0, 1, 5, 1, 2, 9, 2, 3, 7, 3, 0};
	QVector<float> x;
	for(int i = 0; i < y.size(); ++i) {
		x.append(i);
	}
	const DataKey yKey = DataKey::raw("dev", "mag");
	const DataKey xKey = DataKey::raw("dev", "hz");
	scopy::acq::DataStore store;
	store.write(yKey, y);
	store.write(xKey, x);

	InstrumentTemplate shell;
	AcqPlotManager mgr(&store, nullptr, &shell);
	AcqPlot *plot = mgr.addPlot("P", AcqPlotKind::Basic);
	auto *curve = qobject_cast<AcqCurveChannel *>(mgr.addChannel(plot, scopy::acq::ReprKind::Curve, yKey, xKey));
	QVERIFY(curve);
	curve->xAxis()->setInterval(0, y.size() - 1);
	curve->pull(y.size());

	AcqMarkerController mc(curve);
	mc.bind();
	mc.setEnabled(true);
	mc.setMarkerType(PlotMarkerController::MC_MANUAL);
	auto markerX = [&mc]() { return mc.markerInfo().first().peak.x; };

	QVERIFY(mc.stepToPeak(0, Step::Highest));
	QCOMPARE(markerX(), 5.0);
	QVERIFY(mc.stepToPeak(0, Step::Right));
	QCOMPARE(markerX(), 8.0);
	QVERIFY(!mc.stepToPeak(0, Step::Right));
	QVERIFY(mc.stepToPeak(0, Step::Higher));
	QCOMPARE(markerX(), 5.0);
	QVERIFY(mc.stepToPeak(0, Step::Lower));
	QCOMPARE(markerX(), 8.0);
	QVERIFY(mc.stepToPeak(0, Step::Left));
	QCOMPARE(markerX(), 5.0);
	QVERIFY(mc.stepToPeak(0, Step::Left));
	QCOMPARE(markerX(), 2.0);

	mc.moveManualMarker(1, 8.0);
	QCOMPARE(mc.markerInfo().at(1).peak.x, 8.0);
	QCOMPARE(mc.markerInfo().at(1).peak.y, 7.0);
}

void TST_AcqMarkerController::stepSkipsLowBumps()
{
	QVector<float> y(70, 0);
	y[4] = 50;
	for(int i = 6; i <= 28; i += 2) {
		y[i] = 1;
	}
	y[30] = 40;
	for(int i = 0; i < 9; ++i) {
		y[34 + 4 * i] = 10 + i;
	}
	QVector<float> x;
	for(int i = 0; i < y.size(); ++i) {
		x.append(i);
	}
	const DataKey yKey = DataKey::raw("dev", "mag");
	const DataKey xKey = DataKey::raw("dev", "hz");
	scopy::acq::DataStore store;
	store.write(yKey, y);
	store.write(xKey, x);

	InstrumentTemplate shell;
	AcqPlotManager mgr(&store, nullptr, &shell);
	AcqPlot *plot = mgr.addPlot("P", AcqPlotKind::Basic);
	auto *curve = qobject_cast<AcqCurveChannel *>(mgr.addChannel(plot, scopy::acq::ReprKind::Curve, yKey, xKey));
	QVERIFY(curve);
	curve->xAxis()->setInterval(0, y.size() - 1);
	curve->pull(y.size());

	AcqMarkerController mc(curve);
	mc.bind();
	mc.setEnabled(true);
	mc.setMarkerType(PlotMarkerController::MC_MANUAL);
	auto markerX = [&mc]() { return mc.markerInfo().first().peak.x; };

	QVERIFY(mc.stepToPeak(0, Step::Highest));
	QCOMPARE(markerX(), 4.0);
	QVERIFY(mc.stepToPeak(0, Step::Right));
	QCOMPARE(markerX(), 30.0);
	QVERIFY(mc.stepToPeak(0, Step::Left));
	QCOMPARE(markerX(), 4.0);
	QVERIFY(mc.stepToPeak(0, Step::Lower));
	QCOMPARE(markerX(), 30.0);
	QVERIFY(mc.stepToPeak(0, Step::Lower));
	QCOMPARE(markerX(), 66.0);
}

void TST_AcqMarkerController::manualHandlesFollowTypeAndEnable()
{
	const DataKey yKey = DataKey::raw("dev", "mag");
	const DataKey xKey = DataKey::raw("dev", "hz");
	scopy::acq::DataStore store;
	store.write(yKey, QVector<float>{0, 1, 5, 1, 0});
	store.write(xKey, QVector<float>{0, 1, 2, 3, 4});

	InstrumentTemplate shell;
	AcqPlotManager mgr(&store, nullptr, &shell);
	AcqPlot *plot = mgr.addPlot("P", AcqPlotKind::Basic);
	auto *curve = qobject_cast<AcqCurveChannel *>(mgr.addChannel(plot, scopy::acq::ReprKind::Curve, yKey, xKey));
	QVERIFY(curve);
	curve->xAxis()->setInterval(0, 4);
	curve->pull(5);
	auto handles = [plot]() { return plot->plot()->findChildren<PlotAxisHandle *>(); };

	AcqMarkerController mc(curve);
	mc.bind();
	mc.setEnabled(true);
	mc.setNrOfMarkers(3);
	mc.setMarkerType(PlotMarkerController::MC_MANUAL);
	QCOMPARE(handles().size(), 3);
	mc.moveManualMarker(1, 2.0);

	mc.setEnabled(false);
	for(PlotAxisHandle *h : handles()) {
		QVERIFY(h->handle()->isHidden());
	}
	mc.setEnabled(true);
	QVERIFY(!handles().first()->handle()->isHidden());

	mc.setNrOfMarkers(2);
	QCOMPARE(handles().size(), 2);
	QCOMPARE(mc.markerInfo().at(1).peak.x, 2.0);

	mc.setMarkerType(PlotMarkerController::MC_NONE);
	QVERIFY(handles().isEmpty());
	QVERIFY(mc.markerInfo().isEmpty());

	mc.setMarkerType(PlotMarkerController::MC_MANUAL);
	QCOMPARE(mc.markerInfo().at(1).peak.x, 2.0);
	mc.setMarkerType(PlotMarkerController::MC_PEAK);
	QVERIFY(handles().isEmpty());
	QCOMPARE(mc.markerInfo().first().peak.x, 2.0);
}

void TST_AcqMarkerController::manualMarkersStartOnPeaksThenSpread()
{
	Fixture f({0, 5, 0, 0, 0, 0, 9, 0, 0});
	f.mc->setNrOfMarkers(4);
	f.mc->setMarkerType(PlotMarkerController::MC_MANUAL);
	QCOMPARE(f.names(), (QStringList{"M1", "M2", "M3", "M4"}));
	QCOMPARE(f.xs(), (QList<double>{6, 1, 4.8, 6.4}));
}

void TST_AcqMarkerController::peaksAreRankedByHeight()
{
	Fixture f({0, 5, 0, 7, 0, 9, 0});
	f.mc->setNrOfMarkers(2);
	f.mc->setMarkerType(PlotMarkerController::MC_PEAK);
	QCOMPARE(f.names(), (QStringList{"P1", "P2"}));
	QCOMPARE(f.xs(), (QList<double>{5, 3}));
}

void TST_AcqMarkerController::harmonicsFollowTheFundamental()
{
	QVector<float> y(42, -100);
	y[0] = 0;
	y[10] = -10;
	y[21] = -40;
	y[29] = -50;
	y[40] = -60;
	Fixture f(y);
	f.mc->setNrOfMarkers(5);
	f.mc->setMarkerType(PlotMarkerController::MC_HARMONICS);
	QCOMPARE(f.names(), (QStringList{"F0", "H2", "H3", "H4"}));
	QCOMPARE(f.xs(), (QList<double>{10, 21, 29, 40}));
	const auto markers = f.plot->plot()->plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
	QCOMPARE(std::count_if(markers.begin(), markers.end(), [](QwtPlotItem *m) { return m->isVisible(); }), 4);
}

void TST_AcqMarkerController::harmonicsOfALowFundamentalSkipDc()
{
	QVector<float> y(1024, -100);
	y[0] = 0;
	y[3] = -10;
	y[6] = -40;
	y[9] = -50;
	Fixture f(y);
	f.mc->setNrOfMarkers(3);
	f.mc->setMarkerType(PlotMarkerController::MC_HARMONICS);
	QCOMPARE(f.xs(), (QList<double>{3, 6, 9}));
}

void TST_AcqMarkerController::readoutKeepsDbWithoutPrefix()
{
	MarkerPanel panel;
	panel.newChannel("CH1", QPen(Qt::red));
	panel.setYUnit("dBV");
	QList<PlotMarkerController::MarkerInfo> info{{"M1", nullptr, {1250, 0.5, 0}},
						     {"M2", nullptr, {3500, -20.5, 0}}};
	auto *label = panel.findChild<MarkerLabel *>()->findChild<QLabel *>();

	panel.updateChannel("CH1", info);
	QVERIFY(label->text().contains("0.50 dBV"));
	QVERIFY(label->text().contains("-20.50 dBV"));

	panel.setDelta(true);
	panel.updateChannel("CH1", info);
	QVERIFY(label->text().contains("1.25 kHz"));
	QVERIFY(label->text().contains("ΔM2"));
	QVERIFY(label->text().contains("2.25 kHz"));
	QVERIFY(label->text().contains("-21.00 dB<"));
}

QTEST_MAIN(TST_AcqMarkerController)
#include "tst_acqmarkercontroller.moc"
