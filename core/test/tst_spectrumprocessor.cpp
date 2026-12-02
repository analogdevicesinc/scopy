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
#include <core/acq_engine/genalyzerfftprocessor.h>
#include <core/acq_engine/spectrumprocessor.h>

#include <QRandomGenerator>
#include <QTest>

#include <cmath>

using namespace scopy::acq;

using Averaging = SpectrumProcessor::Averaging;
using Unit = SpectrumProcessor::Unit;

class TST_SpectrumProcessor : public QObject
{
	Q_OBJECT

private:
	const DataKey m_in = DataKey::withStage(QStringLiteral("fft"), QStringLiteral("ch"), QStringLiteral("db"));
	const DataKey m_out =
		DataKey::withStage(QStringLiteral("spec"), QStringLiteral("ch"), QStringLiteral("spectrum"));

	// Feeds `frames` through a fresh block, returning what it wrote for the last one.
	QVector<float> run(Averaging mode, int depth, const QList<QVector<float>> &frames, Unit unit = Unit::DBFS,
			   double fullScale = 1.0)
	{
		DataStore store;
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setAveragingStore(&store);
		proc.setAveraging(mode);
		proc.setHistory(depth);
		proc.setUnit(unit);
		proc.setFullScaleVolts(fullScale);
		for(const QVector<float> &f : frames) {
			store.write(m_in, f);
			proc.process(&store);
		}
		return store.latestAs<QVector<float>>(m_out).value_or(QVector<float>{});
	}

	static void compare(const QVector<float> &got, const QVector<float> &want)
	{
		QCOMPARE(got.size(), want.size());
		for(int i = 0; i < got.size(); ++i) {
			QVERIFY2(std::abs(got[i] - want[i]) < 1e-3f,
				 qPrintable(QStringLiteral("bin %1: %2 != %3").arg(i).arg(got[i]).arg(want[i])));
		}
	}

private Q_SLOTS:
	void sampleIsPassthrough() { compare(run(Averaging::Sample, 5, {{-10, -20}, {-30, -40}}), {-30, -40}); }

	void peakHoldContinuous()
	{
		compare(run(Averaging::PeakHoldContinuous, 1, {{-10, -20}, {-5, -30}, {-50, -50}}), {-5, -20});
	}

	void minHoldContinuous()
	{
		compare(run(Averaging::MinHoldContinuous, 1, {{-10, -20}, {-5, -30}, {-8, -10}}), {-10, -30});
	}

	void peakHoldForgetsOldFrames()
	{
		// Depth 2: the first frame's -1 has left the window.
		compare(run(Averaging::PeakHold, 2, {{-1, -1}, {-10, -20}, {-5, -30}}), {-5, -20});
	}

	void minHoldWindow() { compare(run(Averaging::MinHold, 2, {{-90, -90}, {-10, -20}, {-5, -30}}), {-10, -30}); }

	void linearRmsAveragesPower()
	{
		// 0 dB and -10 dB are powers 1 and 0.1; their mean 0.55 is -2.596 dB.
		const float want = static_cast<float>(10.0 * std::log10(0.55));
		compare(run(Averaging::LinearRMS, 2, {{0}, {-10}}), {want});
	}

	void linearDbAveragesDecibels() { compare(run(Averaging::LinearDB, 2, {{-50}, {0}, {-10}}), {-5}); }

	void exponentialDb()
	{
		// a0 = -40; a1 = -20/4 + 3*(-40)/4 = -35.
		compare(run(Averaging::ExponentialDB, 4, {{-40}, {-20}}), {-35});
	}

	void exponentialRms()
	{
		// Powers 1 and 0.1 at depth 2: 0.55 again, from the recursive form.
		const float want = static_cast<float>(10.0 * std::log10(0.55));
		compare(run(Averaging::ExponentialRMS, 2, {{-10}, {0}}), {want});
	}

	void frameLengthChangeRestartsHistory()
	{
		compare(run(Averaging::PeakHoldContinuous, 1, {{0, 0}, {-10, -10, -10}}), {-10, -10, -10});
	}

	void modeChangeRestartsHistory()
	{
		DataStore store;
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setAveraging(Averaging::PeakHoldContinuous);
		store.write(m_in, QVector<float>{0});
		proc.process(&store);
		proc.setAveraging(Averaging::MinHoldContinuous);
		store.write(m_in, QVector<float>{-10});
		proc.process(&store);
		compare(store.latestAs<QVector<float>>(m_out).value(), {-10});
	}

	// What the window should hold: the newest `depth` same-length frames, folded from scratch.
	static QVector<float> reference(Averaging mode, int depth, const QList<QVector<float>> &frames)
	{
		const int n = frames.last().size();
		int first = frames.size() - 1;
		while(first > 0 && frames.size() - first < depth && frames[first - 1].size() == n) {
			--first;
		}
		QVector<float> out(n);
		for(int i = 0; i < n; ++i) {
			double acc = mode == Averaging::PeakHold ? -1e9 : mode == Averaging::MinHold ? 1e9 : 0.0;
			for(int f = first; f < frames.size(); ++f) {
				const double v = frames[f][i];
				switch(mode) {
				case Averaging::PeakHold:
					acc = std::max(acc, v);
					break;
				case Averaging::MinHold:
					acc = std::min(acc, v);
					break;
				case Averaging::LinearRMS:
					acc += std::pow(10.0, v / 10.0);
					break;
				default:
					acc += v;
				}
			}
			const double count = frames.size() - first;
			out[i] = mode == Averaging::LinearRMS ? 10.0 * std::log10(acc / count)
				: mode == Averaging::LinearDB ? acc / count
							      : acc;
		}
		return out;
	}

	void windowMatchesReference_data()
	{
		QTest::addColumn<int>("mode");
		QTest::newRow("peak") << static_cast<int>(Averaging::PeakHold);
		QTest::newRow("min") << static_cast<int>(Averaging::MinHold);
		QTest::newRow("rms") << static_cast<int>(Averaging::LinearRMS);
		QTest::newRow("db") << static_cast<int>(Averaging::LinearDB);
	}

	// The sliding window must equal a rescan every frame, across history and frame-length changes.
	void windowMatchesReference()
	{
		QFETCH(int, mode);
		DataStore store;
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setAveragingStore(&store);
		proc.setAveraging(static_cast<Averaging>(mode));
		proc.setHistory(5);

		QRandomGenerator rng(1);
		QList<QVector<float>> fed;
		int count = 0;
		for(int step = 0; step < 60; ++step) {
			if(step == 20) {
				proc.setHistory(9);
			} else if(step == 35) {
				proc.setHistory(3);
			}
			// Quantized so the held value often ties with others and has to be rescanned.
			QVector<float> f(step < 45 ? 4 : 6);
			for(float &v : f) {
				v = -static_cast<float>(rng.bounded(6)) * 10.0f;
			}
			// A longer history fills from what the store kept; a new frame length starts over.
			count = step == 45 ? 1 : std::min(count + 1, proc.history());
			fed.append(f);
			store.write(m_in, f);
			proc.process(&store);
			QCOMPARE(proc.averagedFrames(), count);
			compare(store.latestAs<QVector<float>>(m_out).value(),
				reference(static_cast<Averaging>(mode), count, fed));
		}
	}

	void windowDoesNotDrift_data() { windowMatchesReference_data(); }

	// A rare loud frame among quiet ones: the running sum must still match a rescan much later.
	void windowDoesNotDrift()
	{
		QFETCH(int, mode);
		DataStore store;
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setAveragingStore(&store);
		proc.setAveraging(static_cast<Averaging>(mode));
		proc.setHistory(4);

		QRandomGenerator rng(2);
		QList<QVector<float>> fed;
		for(int step = 0; step < 5000; ++step) {
			QVector<float> f(8);
			for(float &v : f) {
				v = step % 8 == 0 ? 0.0f : -110.0f - static_cast<float>(rng.bounded(20));
			}
			fed.append(f);
			store.write(m_in, f);
			proc.process(&store);
		}
		compare(store.latestAs<QVector<float>>(m_out).value(), reference(static_cast<Averaging>(mode), 4, fed));
	}

	void unitsFromFullScale()
	{
		// A 2 V peak full scale: 0 dBFS is 2 Vpeak, sqrt(2) Vrms, 3.0103 dBV.
		const double fs = 2.0;
		const float vrms = static_cast<float>(fs / M_SQRT2);
		compare(run(Averaging::Sample, 1, {{0}}, Unit::VPeak, fs), {2.0f});
		compare(run(Averaging::Sample, 1, {{0}}, Unit::VRms, fs), {vrms});
		compare(run(Averaging::Sample, 1, {{-20}}, Unit::VPeak, fs), {0.2f});
		compare(run(Averaging::Sample, 1, {{0}}, Unit::DBV, fs), {static_cast<float>(20.0 * std::log10(vrms))});
		compare(run(Averaging::Sample, 1, {{0}}, Unit::DBU, fs),
			{static_cast<float>(20.0 * std::log10(vrms / 0.7745966692))});
		compare(run(Averaging::Sample, 1, {{-7}}, Unit::DBFS, fs), {-7});
	}

	// Through a real FFT: the tone's volts must not depend on the window or the FFT size, nor the
	// white noise floor's density, which a per-bin reading moves by the bin's noise bandwidth.
	void voltsAreWindowAndSizeIndependent()
	{
		const double rate = 1e6, fullScale = 2.5, amplitude = 0.5, sigma = 1e-3;
		const DataKey raw =
			DataKey::withStage(QStringLiteral("src"), QStringLiteral("ch"), QStringLiteral("raw"));
		const DataKey freq =
			DataKey::withStage(QStringLiteral("fft"), QStringLiteral("ch"), QStringLiteral("f"));
		QRandomGenerator rng(1);
		for(int nfft : {4096, 65536}) {
			QVector<float> x(nfft);
			for(int i = 0; i < nfft; ++i) {
				// Box-Muller gaussian noise under a coherent tone
				const double u = 1.0 - rng.generateDouble(), v = rng.generateDouble();
				const double noise = sigma * std::sqrt(-2.0 * std::log(u)) * std::cos(2.0 * M_PI * v);
				x[i] = static_cast<float>(amplitude * std::sin(2.0 * M_PI * (nfft / 8) * i / nfft) +
							  noise);
			}
			for(GnWindow w : {GnWindowNoWindow, GnWindowHann, GnWindowBlackmanHarris}) {
				DataStore store;
				GenalyzerFFTProcessor fft(raw, m_in, freq, nfft, rate, w);
				SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out, &fft);
				proc.setFullScaleVolts(fullScale);
				auto read = [&](Unit unit) {
					proc.setUnit(unit);
					store.write(raw, x);
					fft.process(&store);
					proc.process(&store);
					return store.latestAs<QVector<float>>(m_out).value();
				};
				const QVector<float> peak = read(Unit::VPeak);
				const QString what = QStringLiteral("nfft %1, window %2").arg(nfft).arg(w);
				QVERIFY2(std::abs(peak[nfft / 8] - amplitude * fullScale) < 1e-3,
					 qPrintable(what + QStringLiteral(": %1 Vpeak").arg(peak[nfft / 8])));
				const QVector<float> density = read(Unit::VRmsPerSqrtHz);
				double power = 0.0;
				for(int i = nfft / 4; i < nfft / 2; ++i) {
					power += double(density[i]) * density[i];
				}
				const double got = std::sqrt(power / (nfft / 4));
				// One-sided: the noise's variance spreads over rate/2
				const double want = sigma * fullScale * std::sqrt(2.0 / rate);
				QVERIFY2(std::abs(got / want - 1.0) < 0.05,
					 qPrintable(what + QStringLiteral(": %1 V/rtHz, want %2").arg(got).arg(want)));
			}
		}
	}

	void windowClaimsStoreHistory()
	{
		DataStore store;
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setAveragingStore(&store);
		proc.setHistory(4);
		auto fill = [&]() {
			for(int i = 0; i < 10; ++i) {
				store.write(m_in, QVector<float>{0});
			}
			return store.depth(m_in);
		};
		QCOMPARE(fill(), std::size_t(1));
		proc.setAveraging(Averaging::LinearDB);
		QCOMPARE(fill(), std::size_t(5));
		proc.setHistory(2);
		QCOMPARE(fill(), std::size_t(3));
		proc.setAveraging(Averaging::ExponentialDB);
		QCOMPARE(fill(), std::size_t(1));
	}

	void historyIsCapped()
	{
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setHistory(100000);
		QCOMPARE(proc.history(), SpectrumProcessor::kMaxHistory);
	}

	void streamInfoCarriesUnit()
	{
		SpectrumProcessor proc(QStringLiteral("spec"), m_in, m_out);
		proc.setUnit(Unit::DBV);
		const std::optional<StreamInfo> info = proc.streamInfo(m_out);
		QVERIFY(info.has_value());
		QCOMPARE(info->unit, QStringLiteral("dBV"));
		QCOMPARE(info->kind, ReprKind::Curve);
		QVERIFY(!proc.streamInfo(m_in).has_value());
	}
};

QTEST_MAIN(TST_SpectrumProcessor)
#include "tst_spectrumprocessor.moc"
