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

#include <QTest>

#include <cmath>
#include <memory>

using namespace scopy::acq;

class TST_GenalyzerFFTProcessor : public QObject
{
	Q_OBJECT

private:
	static constexpr double kFs = 20e6;

	struct Channel
	{
		DataKey in;
		std::unique_ptr<GenalyzerFFTProcessor> proc;
		GenalyzerResultsSnapshot last;
	};

	std::unique_ptr<Channel> makeChannel(const QString &name, int nfft, GenalyzerConfig cfg = {})
	{
		auto c = std::make_unique<Channel>();
		c->in = DataKey::withStage(QStringLiteral("src"), name, QStringLiteral("raw"));
		c->proc = std::make_unique<GenalyzerFFTProcessor>(
			c->in, DataKey::withStage(name, QStringLiteral("fft"), QStringLiteral("db")),
			DataKey::withStage(name, QStringLiteral("fft"), QStringLiteral("freq")), nfft, kFs);
		cfg.enabled = true;
		c->proc->setConfig(cfg);
		Channel *raw = c.get();
		connect(c->proc.get(), &GenalyzerFFTProcessor::analysisReady, this,
			[raw](const GenalyzerResultsSnapshot &r) { raw->last = r; });
		return c;
	}

	// A coherent tone, so every metric has an exact expected value.
	static QVector<float> tone(int nfft, int cycles, double amplitude)
	{
		QVector<float> s(nfft);
		for(int i = 0; i < nfft; ++i)
			s[i] = static_cast<float>(amplitude * std::sin(2.0 * M_PI * cycles * i / nfft));
		return s;
	}

	static double value(const GenalyzerResultsSnapshot &r, const QString &key)
	{
		const int i = r.keys.indexOf(key);
		return i < 0 ? NAN : r.values[i];
	}

	static void run(DataStore &store, Channel &c, int nfft, int cycles = 1001)
	{
		c.last = {};
		store.write(c.in, tone(nfft, cycles, 0.5));
		c.proc->process(&store);
		const double fbin = kFs / nfft;
		const double freq = value(c.last, QStringLiteral("A:freq"));
		QVERIFY2(std::abs(freq - cycles * fbin) < fbin / 2,
			 qPrintable(
				 QStringLiteral("nfft %1: A:freq %2, want %3").arg(nfft).arg(freq).arg(cycles * fbin)));
		// Half full scale, against a full-scale sine reference
		const double mag = value(c.last, QStringLiteral("A:mag_dbfs"));
		QVERIFY2(std::abs(mag - 20 * std::log10(0.5)) < 0.1,
			 qPrintable(QStringLiteral("nfft %1: A:mag_dbfs %2").arg(nfft).arg(mag)));
		// float samples bound the noise floor
		QVERIFY2(value(c.last, QStringLiteral("snr")) > 100,
			 qPrintable(QStringLiteral("nfft %1: snr %2").arg(nfft).arg(value(c.last, "snr"))));
	}

private Q_SLOTS:
	void autoAnalysisAcrossSizes()
	{
		DataStore store;
		auto c = makeChannel(QStringLiteral("a"), 4096);
		for(int nfft : {16384, 4096, 131072, 16384, 65536})
			run(store, *c, nfft);
	}

	void autoAnalysisTwoInstances()
	{
		DataStore store;
		auto a = makeChannel(QStringLiteral("a"), 16384);
		auto b = makeChannel(QStringLiteral("b"), 16384);
		run(store, *a, 16384);
		run(store, *b, 16384, 2001);
		run(store, *a, 16384);
		a->proc->setSampleRate(kFs / 2);
		a->proc->setSampleRate(kFs);
		run(store, *b, 16384, 2001);
		run(store, *a, 16384);
	}

	void fixedToneReconfigures()
	{
		DataStore store;
		GenalyzerConfig cfg;
		cfg.mode = GenalyzerMode::FIXED_TONE;
		cfg.fixed_tone.expected_freq = 1001 * kFs / 16384;
		auto c = makeChannel(QStringLiteral("a"), 16384, cfg);
		run(store, *c, 16384);
		cfg.enabled = true;
		cfg.fixed_tone.ssb_default = 4;
		c->proc->setConfig(cfg);
		run(store, *c, 16384);
	}

	void autoAnalysisComplex()
	{
		const int nfft = 16384;
		const int cycles = -1001;
		const DataKey i = DataKey::withStage(QStringLiteral("src"), QStringLiteral("i"), QStringLiteral("raw"));
		const DataKey q = DataKey::withStage(QStringLiteral("src"), QStringLiteral("q"), QStringLiteral("raw"));
		GenalyzerFFTProcessor proc(
			i, q, DataKey::withStage(QStringLiteral("iq"), QStringLiteral("fft"), QStringLiteral("db")),
			DataKey::withStage(QStringLiteral("iq"), QStringLiteral("fft"), QStringLiteral("freq")), nfft,
			kFs);
		GenalyzerConfig cfg;
		cfg.enabled = true;
		proc.setConfig(cfg);
		GenalyzerResultsSnapshot last;
		connect(&proc, &GenalyzerFFTProcessor::analysisReady, this,
			[&last](const GenalyzerResultsSnapshot &r) { last = r; });
		QVector<float> is(nfft), qs(nfft);
		for(int n = 0; n < nfft; ++n) {
			is[n] = static_cast<float>(0.5 * std::cos(2.0 * M_PI * cycles * n / nfft));
			qs[n] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * cycles * n / nfft));
		}
		DataStore store;
		store.write(i, is);
		store.write(q, qs);
		proc.process(&store);
		const double fbin = kFs / nfft;
		QVERIFY2(std::abs(value(last, QStringLiteral("A:ffinal")) - cycles * fbin) < fbin / 2,
			 qPrintable(QStringLiteral("A:ffinal %1").arg(value(last, QStringLiteral("A:ffinal")))));
		QVERIFY(value(last, QStringLiteral("snr")) > 100);
	}

	void thdIsReported()
	{
		DataStore store;
		auto c = makeChannel(QStringLiteral("a"), 16384);
		QVector<float> s = tone(16384, 1001, 0.5);
		const QVector<float> h2 = tone(16384, 2002, 0.005);
		for(int i = 0; i < s.size(); ++i)
			s[i] += h2[i];
		store.write(c->in, s);
		c->proc->process(&store);
		QVERIFY2(std::abs(value(c->last, QStringLiteral("thd")) + 40) < 0.1,
			 qPrintable(QStringLiteral("thd %1").arg(value(c->last, QStringLiteral("thd")))));
	}
};

QTEST_MAIN(TST_GenalyzerFFTProcessor)
#include "tst_genalyzerfftprocessor.moc"
