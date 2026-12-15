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

#include "spectrumprocessor.h"

#include "acquisitionengine.h"
#include "datastore.h"
#include "genalyzerfftprocessor.h"

#include <gui/style.h>
#include <gui/widgets/menucombo.h>
#include <gui/widgets/menusectionwidget.h>
#include <gui/widgets/menuspinbox.h>

#include <QMutexLocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace scopy;
using namespace scopy::acq;

namespace {

// dBu is referenced to 0.775 Vrms (1 mW into 600 ohm).
constexpr double kDbuRefVrms = 0.7745966692;

// Below anything a 12-bit converter can show; keeps log10(0) out of the power domain.
constexpr float kFloorDb = -300.0f;

inline double dbToPower(float db) { return std::exp(static_cast<double>(db) * (M_LN10 / 10.0)); }
inline float powerToDb(double p) { return p > 0.0 ? static_cast<float>(10.0 * std::log10(p)) : kFloorDb; }

} // namespace

SpectrumProcessor::SpectrumProcessor(const QString &name, const DataKey &inputKey, const DataKey &outputKey,
				     const GenalyzerFFTProcessor *fft, QObject *parent)
	: ProcessorBlock(name, parent)
	, m_inputKey(inputKey)
	, m_outputKey(outputKey)
	, m_fft(fft)
{
	storeWatchedKeys({inputKey});
}

void SpectrumProcessor::setAveraging(Averaging mode)
{
	{
		QMutexLocker lk(&m_mutex);
		if(m_averaging == mode) {
			return;
		}
		m_averaging = mode;
		m_historyStale = true;
	}
	reclaimHistory();
	Q_EMIT averagingChanged(mode);
}

SpectrumProcessor::Averaging SpectrumProcessor::averaging() const
{
	QMutexLocker lk(&m_mutex);
	return m_averaging;
}

void SpectrumProcessor::setHistory(int frames)
{
	frames = std::clamp(frames, 1, kMaxHistory);
	{
		QMutexLocker lk(&m_mutex);
		if(m_history == frames) {
			return;
		}
		m_history = frames;
	}
	reclaimHistory();
	Q_EMIT historyChanged(frames);
}

int SpectrumProcessor::history() const
{
	QMutexLocker lk(&m_mutex);
	return m_history;
}

void SpectrumProcessor::setUnit(Unit unit)
{
	{
		QMutexLocker lk(&m_mutex);
		if(m_unit == unit) {
			return;
		}
		m_unit = unit;
	}
	Q_EMIT unitChanged(unit);
}

SpectrumProcessor::Unit SpectrumProcessor::unit() const
{
	QMutexLocker lk(&m_mutex);
	return m_unit;
}

void SpectrumProcessor::setFullScaleVolts(double volts)
{
	QMutexLocker lk(&m_mutex);
	m_fullScaleVolts = volts;
}

double SpectrumProcessor::fullScaleVolts() const
{
	QMutexLocker lk(&m_mutex);
	return m_fullScaleVolts;
}

QStringList SpectrumProcessor::averagingNames()
{
	return {QStringLiteral("Sample"),	 QStringLiteral("Peak hold continuous"),
		QStringLiteral("Peak hold"),	 QStringLiteral("Min hold continuous"),
		QStringLiteral("Min hold"),	 QStringLiteral("Linear RMS"),
		QStringLiteral("Linear dB"),	 QStringLiteral("Exponential RMS"),
		QStringLiteral("Exponential dB")};
}

QStringList SpectrumProcessor::unitNames()
{
	return {QStringLiteral("dBFS"),	 QStringLiteral("dBV"),	 QStringLiteral("dBu"),
		QStringLiteral("Vpeak"), QStringLiteral("Vrms"), QStringLiteral("V/√Hz")};
}

QString SpectrumProcessor::unitSymbol(Unit unit)
{
	switch(unit) {
	case Unit::DBFS:
		return QStringLiteral("dBFS");
	case Unit::DBV:
		return QStringLiteral("dBV");
	case Unit::DBU:
		return QStringLiteral("dBu");
	case Unit::VPeak:
		return QStringLiteral("Vpk");
	case Unit::VRms:
		return QStringLiteral("Vrms");
	case Unit::VRmsPerSqrtHz:
		return QStringLiteral("V/√Hz");
	}
	return {};
}

bool SpectrumProcessor::usesHistory(Averaging mode)
{
	return mode != Averaging::Sample && mode != Averaging::PeakHoldContinuous &&
		mode != Averaging::MinHoldContinuous;
}

bool SpectrumProcessor::isWindowed(Averaging mode)
{
	return usesHistory(mode) && mode != Averaging::ExponentialRMS && mode != Averaging::ExponentialDB;
}

std::optional<StreamInfo> SpectrumProcessor::streamInfo(const DataKey &key) const
{
	if(key != m_outputKey) {
		return std::nullopt;
	}
	StreamInfo info;
	info.label = m_outputKey.channelId();
	info.unit = unitSymbol(unit());
	info.kind = ReprKind::Curve;
	if(m_fft) {
		info.xKey = m_fft->freqKey();
		info.sampleRate = m_fft->sampleRate();
	} else if(auto *eng = qobject_cast<AcquisitionEngine *>(parent())) {
		if(const std::optional<StreamInfo> in = eng->streamInfo(m_inputKey)) {
			info.xKey = in->xKey;
			info.sampleRate = in->sampleRate;
		}
	}
	return info;
}

void SpectrumProcessor::reset()
{
	QMutexLocker lk(&m_mutex);
	m_historyStale = true;
}

void SpectrumProcessor::setAveragingStore(DataStore *store)
{
	m_store = store;
	reclaimHistory();
}

void SpectrumProcessor::reclaimHistory()
{
	if(!m_store) {
		return;
	}
	// One chunk past the window: the frame leaving it is subtracted from the running sum.
	if(isWindowed(averaging())) {
		m_store->claimDepth(m_inputKey, name(), DataStore::Claim::chunks(history() + 1));
	} else {
		m_store->releaseDepth(m_inputKey, name());
	}
}

void SpectrumProcessor::process(DataStore *store)
{
	Averaging mode;
	int depth;
	Unit unit;
	double fullScale;
	{
		QMutexLocker lk(&m_mutex);
		if(m_historyStale) {
			m_acc.clear();
			m_historyStale = false;
		}
		mode = m_averaging;
		depth = m_history;
		unit = m_unit;
		fullScale = m_fullScaleVolts;
	}

	SampleBuffer history;
	if(isWindowed(mode)) {
		history = store->snapshot(m_inputKey);
	} else if(std::optional<SampleVariant> latest = store->latest(m_inputKey)) {
		history.push(std::move(*latest));
	}
	if(history.size() == 0) {
		return;
	}
	// A buffer holds one type, so checking the stream's type covers every frame
	if(history.type() != SampleType::Float32) {
		reportOnce(AcquisitionError::Severity::Warning,
			   QStringLiteral("input %1 is not a float stream").arg(m_inputKey.toString()));
		return;
	}

	store->write(m_outputKey, convert(average(history, mode, depth), unit, fullScale));
}

QVector<float> SpectrumProcessor::average(const SampleBuffer &history, Averaging mode, int depth)
{
	const QVector<float> &db = std::get<QVector<float>>(history.sample(0));
	if(mode == Averaging::Sample) {
		m_averaged.store(1, std::memory_order_relaxed);
		return db;
	}

	const int n = db.size();
	const bool power = mode == Averaging::LinearRMS || mode == Averaging::ExponentialRMS;
	int frames = m_averaged.load(std::memory_order_relaxed);

	if(isWindowed(mode)) {
		frames = foldWindow(history, mode, depth, frames);
	} else if(m_acc.size() != n) {
		// First frame, or a new RBW changed the frame length.
		m_acc.resize(n);
		for(int i = 0; i < n; ++i) {
			m_acc[i] = power ? dbToPower(db[i]) : db[i];
		}
		frames = 1;
	} else {
		// a = (x + (N-1)a) / N, on power or on dB.
		const double k = 1.0 / depth;
		for(int i = 0; i < n; ++i) {
			switch(mode) {
			case Averaging::PeakHoldContinuous:
				m_acc[i] = std::max<double>(m_acc[i], db[i]);
				break;
			case Averaging::MinHoldContinuous:
				m_acc[i] = std::min<double>(m_acc[i], db[i]);
				break;
			default:
				m_acc[i] = (power ? dbToPower(db[i]) : db[i]) * k + m_acc[i] * (1.0 - k);
				break;
			}
		}
		frames = usesHistory(mode) ? std::min(frames + 1, depth) : frames + 1;
	}
	m_averaged.store(frames, std::memory_order_relaxed);
	m_last = db;

	const bool linear = mode == Averaging::LinearRMS || mode == Averaging::LinearDB;
	const double scale = linear ? 1.0 / frames : 1.0;
	QVector<float> out(n);
	for(int i = 0; i < n; ++i) {
		out[i] = power ? powerToDb(m_acc[i] * scale) : static_cast<float>(m_acc[i] * scale);
	}
	return out;
}

int SpectrumProcessor::foldWindow(const SampleBuffer &history, Averaging mode, int depth, int frames)
{
	const bool rms = mode == Averaging::LinearRMS;
	const bool hold = mode == Averaging::PeakHold || mode == Averaging::MinHold;
	auto value = [rms](float db) { return rms ? dbToPower(db) : static_cast<double>(db); };
	auto fold = [mode](double acc, double v) {
		switch(mode) {
		case Averaging::PeakHold:
			return std::max(acc, v);
		case Averaging::MinHold:
			return std::min(acc, v);
		default:
			return acc + v;
		}
	};

	// Newest first; stops at a frame of another length (an older RBW), which cannot be combined.
	const int n = static_cast<int>(history.size());
	std::vector<const float *> rows;
	for(std::size_t i = 0; i < std::min<std::size_t>(history.depth(), depth + 1); ++i) {
		const QVector<float> &f = std::get<QVector<float>>(history.sample(i));
		if(f.size() != n) {
			break;
		}
		rows.push_back(f.constData());
	}
	const float *db = rows[0];

	// The accumulator holds rows[1..frames] when the frame behind the newest is the one folded
	// last: add the newest and, once the window is full, take out rows[depth] as it leaves.
	const bool inSync = m_acc.size() == n && frames > 0 && frames <= depth &&
		static_cast<int>(rows.size()) > frames && rows[1] == m_last.constData();
	// Adding and subtracting drifts the sums, so they are re-summed once per window
	if(!inSync || m_folds >= depth) {
		m_folds = 0;
		const int count = std::min<int>(rows.size(), depth);
		m_acc.resize(n);
		for(int i = 0; i < n; ++i) {
			m_acc[i] = value(db[i]);
		}
		for(int f = 1; f < count; ++f) {
			for(int i = 0; i < n; ++i) {
				m_acc[i] = fold(m_acc[i], value(rows[f][i]));
			}
		}
		return count;
	}

	const float *leaving = frames == depth ? rows[depth] : nullptr;
	for(int i = 0; i < n; ++i) {
		const double v = value(db[i]);
		m_acc[i] = fold(m_acc[i], v);
		if(!leaving) {
			continue;
		}
		if(!hold) {
			m_acc[i] -= value(leaving[i]);
		} else if(leaving[i] == m_acc[i] && v != m_acc[i]) {
			// The held value is leaving; the new one is somewhere in the rest of the window.
			double h = v;
			for(int f = 1; f < depth; ++f) {
				h = fold(h, rows[f][i]);
			}
			m_acc[i] = h;
		}
	}
	++m_folds;
	return leaving ? depth : frames + 1;
}

QVector<float> SpectrumProcessor::convert(const QVector<float> &db, Unit unit, double fullScale) const
{
	if(unit == Unit::DBFS) {
		return db;
	}

	// 0 dBFS is a full-scale sine: `fullScale` volts peak, fullScale/sqrt(2) volts RMS.
	const double vrmsFs = fullScale / M_SQRT2;
	QVector<float> out(db.size());

	if(unit == Unit::DBV || unit == Unit::DBU) {
		const double ref = unit == Unit::DBV ? 1.0 : kDbuRefVrms;
		const float offset = static_cast<float>(20.0 * std::log10(std::max(vrmsFs, 1e-30) / ref));
		for(int i = 0; i < db.size(); ++i) {
			out[i] = db[i] + offset;
		}
		return out;
	}

	double scale = unit == Unit::VPeak ? fullScale : vrmsFs;
	if(unit == Unit::VRmsPerSqrtHz && m_fft) {
		// Per-bin RMS over the noise bandwidth of one bin.
		const double fs = m_fft->sampleRate();
		const int nfft = m_fft->nfft();
		if(fs > 0.0 && nfft > 0) {
			scale /= std::sqrt(GenalyzerFFTProcessor::enbwBins(m_fft->window()) * fs / nfft);
		}
	}
	for(int i = 0; i < db.size(); ++i) {
		out[i] = static_cast<float>(scale * std::pow(10.0, db[i] / 20.0));
	}
	return out;
}

QWidget *SpectrumProcessor::createSettingsWidget(QWidget *parent)
{
	auto *section = new MenuSectionWidget();
	Style::setStyle(section, style::properties::widget::border);
	section->contentLayout()->setSpacing(10);

	auto *avgCombo = new MenuCombo(QStringLiteral("Averaging"), section);
	avgCombo->combo()->addItems(averagingNames());
	avgCombo->combo()->setCurrentIndex(static_cast<int>(averaging()));
	section->contentLayout()->addWidget(avgCombo);

	auto *depthSpin = new gui::MenuSpinbox(QStringLiteral("History"), history(), QStringLiteral("frames"), 1,
					       kMaxHistory, true, false, false, section);
	depthSpin->setIncrementMode(gui::MenuSpinbox::IS_FIXED);
	depthSpin->setVisible(usesHistory(averaging()));
	section->contentLayout()->addWidget(depthSpin);

	auto *unitCombo = new MenuCombo(QStringLiteral("Units"), section);
	unitCombo->combo()->addItems(unitNames());
	unitCombo->combo()->setCurrentIndex(static_cast<int>(unit()));
	section->contentLayout()->addWidget(unitCombo);

	connect(avgCombo->combo(), &QComboBox::currentIndexChanged, this,
		[this](int i) { setAveraging(static_cast<Averaging>(i)); });
	connect(this, &SpectrumProcessor::averagingChanged, section, [avgCombo, depthSpin](Averaging m) {
		QSignalBlocker b(avgCombo->combo());
		avgCombo->combo()->setCurrentIndex(static_cast<int>(m));
		depthSpin->setVisible(usesHistory(m));
	});
	connect(depthSpin, &gui::MenuSpinbox::valueChanged, this,
		[this](double v) { setHistory(static_cast<int>(v)); });
	connect(this, &SpectrumProcessor::historyChanged, depthSpin,
		[depthSpin](int n) { depthSpin->setValueSilent(n); });
	connect(unitCombo->combo(), &QComboBox::currentIndexChanged, this,
		[this](int i) { setUnit(static_cast<Unit>(i)); });
	connect(this, &SpectrumProcessor::unitChanged, unitCombo, [unitCombo](Unit u) {
		QSignalBlocker b(unitCombo->combo());
		unitCombo->combo()->setCurrentIndex(static_cast<int>(u));
	});

	return withBaseSettings(section, parent);
}

#include "moc_spectrumprocessor.cpp"
