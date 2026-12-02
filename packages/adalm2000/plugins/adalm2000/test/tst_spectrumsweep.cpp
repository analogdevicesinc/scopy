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

#include "spectrumsweep.h"

#include <QTest>

using namespace scopy::adalm2000::spec;

class TST_SpectrumSweep : public QObject
{
	Q_OBJECT
	static constexpr int FFT = 8192;

private Q_SLOTS:
	void fullBandRunsAtTheMaximumRate()
	{
		QCOMPARE(oversamplingFor(MAX_STOP_HZ), 1);
		QCOMPARE(sampleRateFor(MAX_STOP_HZ), MAX_SAMPLE_RATE);
	}

	void rateStillCoversTheStopFrequency()
	{
		for(double stop : {1e3, 7.3e3, 1e6, 12.5e6, 33e6}) {
			QVERIFY2(sampleRateFor(stop) / 2.0 >= stop, qPrintable(QString::number(stop)));
		}
		// 1 MHz: 100 MSPS / 50 = 2 MSPS exactly.
		QCOMPARE(oversamplingFor(1e6), 50);
	}

	void stopIsClampedToTheBand()
	{
		QCOMPARE(oversamplingFor(1e9), 1);
		QCOMPARE(oversamplingFor(0.0), oversamplingFor(MIN_STOP_HZ));
	}

	void rateSnapsToTheNearestDivider()
	{
		QCOMPARE(oversamplingForRate(1e6), 100);
		QCOMPARE(oversamplingForRate(3e6), 33);
		QCOMPARE(oversamplingForRate(1e9), 1);
		QCOMPARE(oversamplingForRate(1.0), oversamplingFor(MIN_STOP_HZ));
	}

	void fftSizesArePowersOfTwo()
	{
		const QList<int> sizes = fftSizes();
		QCOMPARE(sizes.first(), 256);
		QCOMPARE(sizes.last(), 1 << 18);
		for(int n : sizes) {
			QVERIFY((n & (n - 1)) == 0);
		}
		QCOMPARE(bins(1024), 513);
		QCOMPARE(rbw(1e6, 1000), 1000.0);
	}

	void startIsBoundedByTheStop()
	{
		const Span s = withStart({0, 10e6}, 2e6, FFT);
		QCOMPARE(s.start, 2e6);
		QCOMPARE(s.stop, 10e6);

		const Span clamped = withStart({0, 10e6}, 11e6, FFT);
		QCOMPARE(clamped.stop, 10e6);
		QCOMPARE(clamped.start, 10e6 - minSpanAt(10e6, FFT));

		QCOMPARE(withStart({1e6, 10e6}, -5.0, FFT).start, 0.0);
	}

	void stopIsBoundedByTheStart()
	{
		const Span s = withStop({1e6, 10e6}, 5e6, FFT);
		QCOMPARE(s.start, 1e6);
		QCOMPARE(s.stop, 5e6);

		const Span clamped = withStop({1e6, 10e6}, 0.5e6, FFT);
		QCOMPARE(clamped.start, 1e6);
		QCOMPARE(clamped.stop, 1e6 + minSpanAt(1e6, FFT));

		QCOMPARE(withStop({1e6, 10e6}, 60e6, FFT).stop, MAX_STOP_HZ);
	}

	void centerWinsAndShrinksTheSpanAtTheEdges()
	{
		const Span low = withCenter({0, 10e6}, 100e3, FFT);
		QCOMPARE(low.center(), 100e3);
		QCOMPARE(low.start, 0.0);
		QCOMPARE(low.stop, 200e3);

		const Span high = withCenter({0, 10e6}, 48e6, FFT);
		QCOMPARE(high.center(), 48e6);
		QCOMPARE(high.stop, MAX_STOP_HZ);
		QCOMPARE(high.width(), 4e6);

		const Span free = withCenter({0, 10e6}, 20e6, FFT);
		QCOMPARE(free.center(), 20e6);
		QCOMPARE(free.width(), 10e6);
	}

	void centerOnTheBandEdgeFallsBackToTheMinimumSpan()
	{
		const Span zero = withCenter({0, 10e6}, 0.0, FFT);
		QCOMPARE(zero.start, 0.0);
		QCOMPARE(zero.width(), minSpanAt(0.0, FFT));

		const Span top = withCenter({0, 10e6}, MAX_STOP_HZ, FFT);
		QCOMPARE(top.stop, MAX_STOP_HZ);
		QCOMPARE(top.width(), minSpanAt(MAX_STOP_HZ, FFT));
	}

	void widthWinsAndMovesTheCenterAtTheEdges()
	{
		const Span s = withWidth({10e6, 20e6}, 4e6, FFT);
		QCOMPARE(s.center(), 15e6);
		QCOMPARE(s.width(), 4e6);

		const Span low = withWidth({0, 200e3}, 10e6, FFT);
		QCOMPARE(low.start, 0.0);
		QCOMPARE(low.center(), 5e6);

		const Span high = withWidth({40e6, MAX_STOP_HZ}, 20e6, FFT);
		QCOMPARE(high.stop, MAX_STOP_HZ);
		QCOMPARE(high.center(), MAX_STOP_HZ - 10e6);

		const Span floor = withWidth({10e6, 20e6}, 1.0, FFT);
		QCOMPARE(floor.width(), minSpanAt(floor.stop, FFT));
	}

	void minSpanIsTenBins() { QCOMPARE(minSpan(1e6, 1000), 10e3); }
};

QTEST_GUILESS_MAIN(TST_SpectrumSweep)
#include "tst_spectrumsweep.moc"
