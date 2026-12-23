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

#include "genalyzerfftprocessor.h"

#include "acquisitionengine.h"
#include "acquisitionerror.h"
#include "blockregistry.h"
#include "datastore.h"
#include "genalyzerinputsettings.h"
#include "genalyzersettings.h"
#include "genalyzertransformsettings.h"

#include <gui/widgets/menuonoffswitch.h>

#include <QAbstractButton>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <cstring>
#include <variant>

namespace scopy {
namespace acq {

std::mutex GenalyzerFFTProcessor::s_genalyzerMutex;

namespace {
// Register snapshot type with Qt meta-system once per process so it can be
// passed across queued signal/slot connections.
struct MetatypeRegistrar
{
	MetatypeRegistrar()
	{
		qRegisterMetaType<scopy::acq::GenalyzerConfig>("scopy::acq::GenalyzerConfig");
		qRegisterMetaType<scopy::acq::GenalyzerResultsSnapshot>("scopy::acq::GenalyzerResultsSnapshot");
	}
};
static MetatypeRegistrar s_metatypeRegistrar;
} // namespace

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

GenalyzerFFTProcessor::GenalyzerFFTProcessor(const QString &name, const DataKey &outputKey, const DataKey &freqKey,
					     int nfft, double sampleRate, GnWindow window, QObject *parent)
	: ProcessorBlock(name, parent)
	, m_outputKey(outputKey)
	, m_freqKey(freqKey)
	, m_nfft(nfft)
	, m_sampleRate(sampleRate)
	, m_window(window)
{
	// The watched keys stay empty: no inputs until the reader picks them. Still sized,
	// so the buffers are in a defined state if something calls process() first.
	resizeForNfft(m_nfft, FFTMode::None, 1);
}

GenalyzerFFTProcessor::GenalyzerFFTProcessor(const DataKey &iKey, const DataKey &qKey, const DataKey &outputKey,
					     const DataKey &freqKey, int nfft, double sampleRate, GnWindow window,
					     QObject *parent)
	: ProcessorBlock("genalyzer-fft", parent)
	, m_outputKey(outputKey)
	, m_freqKey(freqKey)
	, m_nfft(nfft)
	, m_sampleRate(sampleRate)
	, m_window(window)
{
	storeWatchedKeys({iKey, qKey});
	resizeForNfft(m_nfft, FFTMode::Complex, 1);
}

GenalyzerFFTProcessor::GenalyzerFFTProcessor(const DataKey &inKey, const DataKey &outputKey, const DataKey &freqKey,
					     int nfft, double sampleRate, GnWindow window, QObject *parent)
	: ProcessorBlock("genalyzer-fft", parent)
	, m_outputKey(outputKey)
	, m_freqKey(freqKey)
	, m_nfft(nfft)
	, m_sampleRate(sampleRate)
	, m_window(window)
{
	storeWatchedKeys({inKey});
	resizeForNfft(m_nfft, FFTMode::Real, 1);
}

GenalyzerFFTProcessor::~GenalyzerFFTProcessor()
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	cleanupAutoConfig();
	cleanupFaConfig();
}

// ---------------------------------------------------------------------------
// Configuration helpers
// ---------------------------------------------------------------------------

namespace {
// The one place the key count maps to a transform. process() re-derives it from
// the count it actually read rather than calling mode(), so that both agree
// without the cycle path reading the key list twice.
GenalyzerFFTProcessor::FFTMode modeForKeyCount(int n)
{
	switch(n) {
	case 1:
		return GenalyzerFFTProcessor::FFTMode::Real;
	case 2:
		return GenalyzerFFTProcessor::FFTMode::Complex;
	default:
		return GenalyzerFFTProcessor::FFTMode::None;
	}
}
} // namespace

GenalyzerFFTProcessor::FFTMode GenalyzerFFTProcessor::mode() const { return modeForKeyCount(watchedKeys().size()); }

void GenalyzerFFTProcessor::setInputs(const QList<DataKey> &keys)
{
	// Rejected, not truncated: three keys is a reader error, and silently running a
	// two-key complex transform on the first two would look like it was accepted.
	if(keys.size() > 2) {
		report(AcquisitionError::Severity::Warning,
		       QStringLiteral("setInputs: %1 keys; the FFT takes at most 2 (1 = real, 2 = complex I/Q)")
			       .arg(keys.size()));
		return;
	}
	// Empty keys would make the block watch a stream that cannot exist, so it would
	// never be scheduled and never say why.
	for(const DataKey &k : keys) {
		if(k.toString().isEmpty()) {
			report(AcquisitionError::Severity::Warning, QStringLiteral("setInputs: empty key rejected"));
			return;
		}
	}
	const QList<DataKey> oldKeys = watchedKeys();
	if(keys == oldKeys) {
		return;
	}

	// Released before the list changes, while the old keys are still known: a claim
	// is keyed (key, claimant), so dropping the list first would leave this block's
	// claim pinning history on a key it no longer reads.
	if(m_avgStore) {
		for(const DataKey &k : oldKeys) {
			m_avgStore->releaseDepth(k, name());
		}
	}

	const FFTMode newMode = modeForKeyCount(keys.size());
	{
		std::lock_guard<std::mutex> lock(s_genalyzerMutex);
		storeWatchedKeys(keys);
		// Complex and real stage differently sized buffers and a different axis, so a
		// mode switch is a resize. process() would catch it on the next cycle anyway;
		// doing it here is what lets the widget read the new bin count immediately.
		resizeForNfft(m_nfft, newMode, qMax(1, m_navg.load(std::memory_order_relaxed)));
		// Both configs carry nfft and the axis type, which the mode decides.
		cleanupAutoConfig();
		cleanupFaConfig();
	}

	reclaimAveragingDepth();
	// Outside the mutex: a slot here may read back mode() or nfft(), and
	// s_genalyzerMutex is not recursive.
	Q_EMIT inputsChanged(keys);
}

void GenalyzerFFTProcessor::setSampleRate(double fs)
{
	{
		std::lock_guard<std::mutex> lock(s_genalyzerMutex);
		if(m_sampleRate == fs)
			return;
		m_sampleRate = fs;
		rebuildFreqAxis(mode());
		// Sample rate is baked into both auto and fixed-tone configs; invalidate.
		cleanupAutoConfig();
		cleanupFaConfig();
	}
	Q_EMIT sampleRateChanged(fs);
}

GnWindow GenalyzerFFTProcessor::window() const
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	return m_window;
}

void GenalyzerFFTProcessor::setWindow(GnWindow w)
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	if(m_window == w)
		return;
	m_window = w;
	// The window is baked into gn_config_fftz, so the auto config is stale. The
	// fixed-tone config carries no window, but drop it too rather than leave the
	// two paths invalidated on different rules.
	cleanupAutoConfig();
	cleanupFaConfig();
}

GnRfftScale GenalyzerFFTProcessor::rfftScale() const
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	return m_rfftScale;
}

void GenalyzerFFTProcessor::setRfftScale(GnRfftScale s)
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	m_rfftScale = s;
}

void GenalyzerFFTProcessor::setAveragingStore(DataStore *store)
{
	m_avgStore = store;
	reclaimAveragingDepth();
}

void GenalyzerFFTProcessor::setAveraging(int navg)
{
	const int n = qMax(1, navg);
	if(m_navg.exchange(n, std::memory_order_relaxed) == n)
		return;

	{
		std::lock_guard<std::mutex> lock(s_genalyzerMutex);
		// navg*nfft samples now come in per cycle, so the float->double staging
		// buffers grow; nfft itself is unchanged.
		resizeForNfft(m_nfft, mode(), n);
		// navg is an argument to gn_config_fftz.
		cleanupAutoConfig();
		cleanupFaConfig();
	}
	reclaimAveragingDepth();
	Q_EMIT averagingChanged(n);
}

void GenalyzerFFTProcessor::reclaimAveragingDepth()
{
	if(!m_avgStore)
		return;
	// Chunks, not samples: nfft *is* the chunk length (process() derives it from the
	// newest chunk's size), so one averaged frame is exactly one chunk whatever that
	// length happens to be. Claiming navg*nfft samples instead would make the claim
	// scale with a length it is already expressed in.
	//
	// One claim per watched key under this block's name. A claim replaces that
	// claimant's previous one, so shrinking navg releases the depth too.
	const std::size_t want = static_cast<std::size_t>(qMax(1, m_navg.load(std::memory_order_relaxed)));
	for(const DataKey &k : watchedKeys())
		m_avgStore->claimDepth(k, name(), DataStore::Claim::chunks(want));
}

std::optional<StreamInfo> GenalyzerFFTProcessor::streamInfo(const DataKey &key) const
{
	if(key == m_outputKey) {
		StreamInfo mag;
		mag.label = QStringLiteral("FFT");
		mag.unit = QStringLiteral("dBFS");
		// Read under the same mutex setSampleRate() writes it under; a view asking for
		// a descriptor from the GUI thread races the settings widget otherwise. Taken
		// only on this key — the frequency stream below needs nothing guarded, which is
		// what asking per key rather than per block buys.
		{
			std::lock_guard<std::mutex> lock(s_genalyzerMutex);
			mag.sampleRate = m_sampleRate;
		}
		// The bin frequencies this magnitude stream is indexed by. This is the
		// producer stating a fact about its own output, not a UI control — which is
		// the distinction that matters here: a user picking two keys out of combo
		// boxes was the mechanism removed in d0feff018.
		mag.xKey = m_freqKey;
		mag.kind = ReprKind::Curve;
		return mag;
	}

	if(key == m_freqKey) {
		// Described, so a view can see it exists and label it, but never drawn.
		StreamInfo freq;
		freq.label = QStringLiteral("FFT frequency");
		freq.unit = QStringLiteral("Hz");
		freq.kind = ReprKind::Hidden;
		return freq;
	}

	return std::nullopt;
}

void GenalyzerFFTProcessor::setConfig(const GenalyzerConfig &cfg)
{
	bool enabledChanged = false;
	{
		std::lock_guard<std::mutex> lock(s_genalyzerMutex);
		enabledChanged = (m_cfg.enabled != cfg.enabled);
		m_cfg = cfg;
		cleanupAutoConfig();
		cleanupFaConfig();
	}
	// Outside the mutex: a slot on this signal may read back config() or nfft(),
	// and s_genalyzerMutex is not recursive.
	if(enabledChanged)
		Q_EMIT analysisEnabledChanged(cfg.enabled);
}

QWidget *GenalyzerFFTProcessor::createSettingsWidget(QWidget *parent)
{
	// [input selection] + [transform settings] + [Enable Analysis switch] + inner
	// GenalyzerSettings widget, under the base block controls.
	auto *container = new QWidget;
	auto *layout = new QVBoxLayout(container);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(6);

	// First: which streams the block reads decides whether the rest means
	// anything, and in real mode it is what makes the dBFS reference appear.
	// Both handles come from the engine parent, so this is the real panel rather
	// than one with empty pickers. QObject::parent() qualified: the `parent`
	// parameter shadows it.
	layout->addWidget(new GenalyzerInputSettings(this, engineStore(),
						     qobject_cast<AcquisitionEngine *>(QObject::parent()), container));

	layout->addWidget(new GenalyzerTransformSettings(this, container));

	// A switch, not a button: this is a boolean in a settings menu, so it reads
	// the same as every other toggle on the page.
	auto *enableSwitch = new MenuOnOffSwitch(QStringLiteral("Enable Analysis"), container, false);
	enableSwitch->onOffswitch()->setChecked(m_cfg.enabled);
	layout->addWidget(enableSwitch);

	auto *settings = new GenalyzerSettings(container);
	settings->setConfig(m_cfg);
	layout->addWidget(settings);

	// Inner settings widget edits mode/SSB/etc. but never flips `enabled`.
	connect(settings, &GenalyzerSettings::configChanged, this, [this, enableSwitch](const GenalyzerConfig &cfg) {
		GenalyzerConfig merged = cfg;
		merged.enabled = enableSwitch->onOffswitch()->isChecked();
		setConfig(merged);
	});

	// Enable switch drives `enabled` independently.
	connect(enableSwitch->onOffswitch(), &QAbstractButton::toggled, this, [this, settings](bool on) {
		GenalyzerConfig merged = settings->getConfig();
		merged.enabled = on;
		setConfig(merged);
	});

	return withBaseSettings(container, parent);
}

// ---------------------------------------------------------------------------
// Buffer / axis management
// ---------------------------------------------------------------------------

void GenalyzerFFTProcessor::resizeForNfft(int nfft, FFTMode mode, int navg)
{
	m_nfft = nfft;
	m_sizedForNavg = qMax(1, navg);
	// Input staging holds every frame genalyzer will average; the transform output
	// is one averaged spectrum, so output sizing is nfft-only.
	const int inLen = nfft * m_sizedForNavg;
	if(mode == FFTMode::None) {
		// Nothing to stage and nothing to produce. Sized to zero rather than left at
		// the previous mode's sizes, so a stray process() reads a consistent "no
		// output" rather than writing a stale-length frame.
		m_outBins = 0;
		m_fftOutSize = 0;
		m_iBuf.clear();
		m_qBuf.clear();
		m_realIn.clear();
		m_shifted.clear();
		m_fftOut.clear();
		m_dbBuf.clear();
		rebuildFreqAxis(mode);
		return;
	}
	if(mode == FFTMode::Complex) {
		m_outBins = nfft;
		m_fftOutSize = 2 * nfft;
		m_iBuf.assign(inLen, 0.0);
		m_qBuf.assign(inLen, 0.0);
		m_realIn.clear();
		m_shifted.assign(m_fftOutSize, 0.0);
	} else {
		m_outBins = nfft / 2 + 1;
		m_fftOutSize = 2 * m_outBins;
		m_realIn.assign(inLen, 0.0);
		m_iBuf.clear();
		m_qBuf.clear();
		m_shifted.clear();
	}
	m_fftOut.assign(m_fftOutSize, 0.0);
	m_dbBuf.assign(m_outBins, 0.0);
	rebuildFreqAxis(mode);
}

void GenalyzerFFTProcessor::rebuildFreqAxis(FFTMode mode)
{
	const double rbw = m_sampleRate / m_nfft;
	if(mode == FFTMode::None) {
		m_freqAxis.clear();
		m_lastModeForAxis = mode;
		return;
	}
	if(mode == FFTMode::Complex) {
		m_freqAxis.resize(m_nfft);
		for(int i = 0; i < m_nfft; ++i)
			m_freqAxis[i] = static_cast<float>(i * rbw - m_sampleRate / 2.0);
	} else {
		const int N = m_nfft / 2 + 1;
		m_freqAxis.resize(N);
		for(int i = 0; i < N; ++i)
			m_freqAxis[i] = static_cast<float>(i * rbw);
	}
	m_lastModeForAxis = mode;
}

void GenalyzerFFTProcessor::reset()
{
	std::lock_guard<std::mutex> lock(s_genalyzerMutex);
	std::fill(m_iBuf.begin(), m_iBuf.end(), 0.0);
	std::fill(m_qBuf.begin(), m_qBuf.end(), 0.0);
	std::fill(m_realIn.begin(), m_realIn.end(), 0.0);
	std::fill(m_fftOut.begin(), m_fftOut.end(), 0.0);
	std::fill(m_shifted.begin(), m_shifted.end(), 0.0);
	std::fill(m_dbBuf.begin(), m_dbBuf.end(), 0.0);
	m_lastResults = {};
}

// ---------------------------------------------------------------------------
// FFT cores (must be called with s_genalyzerMutex held)
// ---------------------------------------------------------------------------

int GenalyzerFFTProcessor::runComplexFFT(const QVector<float> &iSamples, const QVector<float> &qSamples, int navg)
{
	const int inLen = m_nfft * navg;
	for(int i = 0; i < inLen; ++i) {
		m_iBuf[i] = static_cast<double>(iSamples[i]);
		m_qBuf[i] = static_cast<double>(qSamples[i]);
	}

	int err = gn_fft(m_fftOut.data(), m_fftOutSize, m_iBuf.data(), inLen, m_qBuf.data(), inLen, navg, m_nfft,
			 m_window);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fft failed err=%1").arg(err));
		return err;
	}

	err = gn_ifftshift(m_shifted.data(), m_fftOutSize, m_fftOut.data(), m_fftOutSize);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_ifftshift failed err=%1").arg(err));
		return err;
	}

	err = gn_db(m_dbBuf.data(), m_outBins, m_shifted.data(), m_fftOutSize);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_db (complex) failed err=%1").arg(err));
		return err;
	}
	return 0;
}

int GenalyzerFFTProcessor::runRealFFT(const QVector<float> &samples, int navg)
{
	const int inLen = m_nfft * navg;
	for(int i = 0; i < inLen; ++i)
		m_realIn[i] = static_cast<double>(samples[i]);

	int err = gn_rfft(m_fftOut.data(), m_fftOutSize, m_realIn.data(), inLen, navg, m_nfft, m_window, m_rfftScale);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_rfft failed err=%1").arg(err));
		return err;
	}

	err = gn_db(m_dbBuf.data(), m_outBins, m_fftOut.data(), m_fftOutSize);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_db (real) failed err=%1").arg(err));
		return err;
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Analysis configuration
// ---------------------------------------------------------------------------

void GenalyzerFFTProcessor::cleanupAutoConfig()
{
	if(m_gnConfig) {
		gn_config_free(&m_gnConfig);
		m_gnConfig = nullptr;
	}
}

void GenalyzerFFTProcessor::cleanupFaConfig()
{
	if(m_faKey) {
		gn_fa_reset(m_faKey);
		std::free(m_faKey);
		m_faKey = nullptr;
	}
}

int GenalyzerFFTProcessor::configureAutoAnalysis()
{
	cleanupAutoConfig();

	// navg must match what runComplexFFT/runRealFFT actually passed — the frames
	// this cycle had, not the configured maximum — or the analysis reads the
	// spectrum with the wrong noise normalisation.
	const size_t navg = static_cast<size_t>(qMax(1, m_configuredFrames));
	int err = gn_config_fftz(static_cast<size_t>(m_nfft) * navg, /*qres=*/1, navg, static_cast<size_t>(m_nfft),
				 m_window, &m_gnConfig);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_config_fftz failed err=%1").arg(err));
		return err;
	}

	err = gn_config_set_sample_rate(m_sampleRate, &m_gnConfig);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning,
		       QStringLiteral("gn_config_set_sample_rate failed err=%1").arg(err));
		return err;
	}

	err = gn_config_fa_auto(m_cfg.auto_params.ssb_width, &m_gnConfig);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_config_fa_auto failed err=%1").arg(err));
		return err;
	}
	return 0;
}

int GenalyzerFFTProcessor::configureFixedToneAnalysis()
{
	cleanupFaConfig();
	m_faKey = strdup("fa");

	int err = gn_fa_create(m_faKey);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_create failed err=%1").arg(err));
		return err;
	}

	const auto &ft = m_cfg.fixed_tone;
	err = gn_fa_fixed_tone(m_faKey, ft.component_label.c_str(), GnFACompTagSignal, ft.expected_freq,
			       ft.ssb_fundamental);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_fixed_tone failed err=%1").arg(err));
		return err;
	}

	if(ft.harmonic_order > 0) {
		err = gn_fa_hd(m_faKey, ft.harmonic_order);
		if(err != 0) {
			report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_hd failed err=%1").arg(err));
			return err;
		}
	}

	err = gn_fa_ssb(m_faKey, GnFASsbDefault, ft.ssb_default);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning,
		       QStringLiteral("gn_fa_ssb(Default) failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_ssb(m_faKey, GnFASsbDC, -1);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_ssb(DC) failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_ssb(m_faKey, GnFASsbSignal, -1);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_ssb(Signal) failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_ssb(m_faKey, GnFASsbWO, -1);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_ssb(WO) failed err=%1").arg(err));
		return err;
	}

	err = gn_fa_fsample(m_faKey, m_sampleRate);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_fsample failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_fdata(m_faKey, m_sampleRate); // no decimation
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_fdata failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_fshift(m_faKey, ft.fshift);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_fshift failed err=%1").arg(err));
		return err;
	}
	err = gn_fa_conv_offset(m_faKey, ft.fshift != 0.0);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fa_conv_offset failed err=%1").arg(err));
		return err;
	}
	return 0;
}

void GenalyzerFFTProcessor::publishResults(size_t results_size, char **rkeys, double *rvalues)
{
	m_lastResults.keys.clear();
	m_lastResults.values.clear();
	m_lastResults.keys.reserve(static_cast<int>(results_size));
	m_lastResults.values.reserve(static_cast<int>(results_size));
	for(size_t i = 0; i < results_size; ++i) {
		m_lastResults.keys.append(QString::fromUtf8(rkeys[i] ? rkeys[i] : ""));
		m_lastResults.values.append(rvalues[i]);
	}
	Q_EMIT analysisReady(m_lastResults);
}

static void freeKeyArray(char **rkeys, size_t count)
{
	if(!rkeys)
		return;
	for(size_t i = 0; i < count; ++i)
		std::free(rkeys[i]);
	std::free(rkeys);
}

void GenalyzerFFTProcessor::performAnalysis(FFTMode mode)
{
	if(m_cfg.isAutoMode()) {
		if(!m_gnConfig) {
			if(configureAutoAnalysis() != 0) {
				cleanupAutoConfig();
				Q_EMIT analysisFailed("auto analysis config failed");
				return;
			}
		}
		char **rkeys = nullptr;
		double *rvalues = nullptr;
		size_t results_size = 0;
		int err = gn_get_fa_results(&rkeys, &rvalues, &results_size, m_fftOut.data(), &m_gnConfig);
		if(err != 0) {
			report(AcquisitionError::Severity::Warning,
			       QStringLiteral("gn_get_fa_results failed err=%1").arg(err));
			Q_EMIT analysisFailed(QStringLiteral("gn_get_fa_results=%1").arg(err));
			return;
		}
		publishResults(results_size, rkeys, rvalues);
		freeKeyArray(rkeys, results_size);
		std::free(rvalues);
		return;
	}

	// Fixed-tone analysis
	if(!m_faKey) {
		if(configureFixedToneAnalysis() != 0) {
			cleanupFaConfig();
			Q_EMIT analysisFailed("fixed-tone analysis config failed");
			return;
		}
	}

	size_t results_size = 0;
	int err = gn_fft_analysis_results_size(&results_size, m_faKey, static_cast<size_t>(m_fftOutSize),
					       static_cast<size_t>(m_outBins));
	if(err != 0) {
		report(AcquisitionError::Severity::Warning,
		       QStringLiteral("gn_fft_analysis_results_size failed err=%1").arg(err));
		Q_EMIT analysisFailed(QStringLiteral("results_size=%1").arg(err));
		return;
	}

	size_t *rkey_sizes = static_cast<size_t *>(std::malloc(results_size * sizeof(size_t)));
	err = gn_fft_analysis_results_key_sizes(rkey_sizes, results_size, m_faKey, static_cast<size_t>(m_fftOutSize),
						static_cast<size_t>(m_outBins));
	if(err != 0) {
		report(AcquisitionError::Severity::Warning,
		       QStringLiteral("gn_fft_analysis_results_key_sizes failed err=%1").arg(err));
		std::free(rkey_sizes);
		Q_EMIT analysisFailed(QStringLiteral("key_sizes=%1").arg(err));
		return;
	}

	char **rkeys = static_cast<char **>(std::malloc(results_size * sizeof(char *)));
	double *rvalues = static_cast<double *>(std::malloc(results_size * sizeof(double)));
	for(size_t i = 0; i < results_size; ++i)
		rkeys[i] = static_cast<char *>(std::malloc(rkey_sizes[i]));
	std::free(rkey_sizes);

	const GnFreqAxisType axisType = (mode == FFTMode::Complex) ? GnFreqAxisTypeDcLeft : GnFreqAxisTypeReal;

	err = gn_fft_analysis(rkeys, results_size, rvalues, results_size, m_faKey, m_fftOut.data(),
			      static_cast<size_t>(m_fftOutSize), static_cast<size_t>(m_outBins), axisType);
	if(err != 0) {
		report(AcquisitionError::Severity::Warning, QStringLiteral("gn_fft_analysis failed err=%1").arg(err));
		freeKeyArray(rkeys, results_size);
		std::free(rvalues);
		Q_EMIT analysisFailed(QStringLiteral("fft_analysis=%1").arg(err));
		return;
	}

	publishResults(results_size, rkeys, rvalues);
	freeKeyArray(rkeys, results_size);
	std::free(rvalues);
}

// ---------------------------------------------------------------------------
// process()
// ---------------------------------------------------------------------------

void GenalyzerFFTProcessor::process(DataStore *store)
{
	// Copied once, then only the copy is read. The list is retargeted from the GUI
	// thread, and while the contract is "disable the block first", one cycle reading
	// two keys at the top and one further down would index past chan[] — a crash
	// where the contract violation should only cost a bad frame. A QList copy is a
	// refcount bump.
	const QList<DataKey> keys = watchedKeys();
	const int nWatched = keys.size();
	const FFTMode currentMode = modeForKeyCount(nWatched);
	if(currentMode == FFTMode::None) {
		// Info, not Warning: with no inputs picked the engine never schedules this
		// block anyway (an empty watch list reads as "ready", so it does run — once
		// per cycle, to say this). reportOnce on all of this function's input
		// messages: they describe the current key mapping, so they would otherwise
		// re-fire every cycle until it is changed.
		reportOnce(AcquisitionError::Severity::Info,
			   QStringLiteral("no inputs selected; pick 1 (real) or 2 (complex I/Q) streams"));
		return;
	}
	// The input's own timeline when its producer declares one, so the bins land at the
	// real frequencies; the settings field's value otherwise. Before any lock is taken:
	// setSampleRate() takes the genalyzer mutex, and streamInfo() calls into other blocks.
	if(auto *eng = qobject_cast<AcquisitionEngine *>(parent())) {
		const std::optional<StreamInfo> info = eng->streamInfo(keys[0]);
		if(info && info->sampleRate > 0.0)
			setSampleRate(info->sampleRate);
	}

	const int navgMax = qMax(1, m_navg.load(std::memory_order_relaxed));

	// nfft is the length of one chunk — one acquisition buffer is one FFT frame,
	// the same thing one input vector is to genalyzer_impl.cpp's work(). It is
	// deliberately *not* derived from the averaging window: averaging stacks more
	// frames in front of the transform, it never shortens the transform itself.
	// Dividing the window by navg instead would latch, because the window is
	// requested as nfft*navg and nfft is then rewritten from it.
	int nfft = 0;
	{
		auto v = store->latestFloat(keys[0]);
		if(!v) {
			if(store->contains(keys[0]))
				reportOnce(AcquisitionError::Severity::Warning,
					   QStringLiteral("input 0 is not numeric; skipping"));
			return;
		}
		nfft = v->size();
	}
	if(nfft <= 0)
		return;

	// Resolve inputs outside the gn_* mutex (DataStore handles its own locking).
	// With navg > 1 the frames genalyzer averages come out of the store's chunk
	// history, so ask for nfft*navg samples rather than the newest chunk alone.
	QVector<float> chan[2];
	int frames = navgMax;
	for(int i = 0; i < nWatched; ++i) {
		QVector<float> s;
		if(navgMax > 1) {
			s = store->windowFloat(keys[i], nfft * navgMax);
		} else {
			auto v = store->latestFloat(keys[i]);
			if(v)
				s = std::move(*v);
		}
		if(s.isEmpty()) {
			if(store->contains(keys[i]))
				reportOnce(AcquisitionError::Severity::Warning,
					   QStringLiteral("input %1 is not numeric; skipping").arg(i));
			return;
		}
		// Whole frames only, and no more than the two channels agree on.
		frames = qMin(frames, s.size() / nfft);
		chan[i] = std::move(s);
	}
	if(frames < 1)
		return;

	// Trim to the newest `frames` frames. window() is right-anchored, so the
	// surplus is at the front — the oldest samples, which is what to drop.
	const int inLen = frames * nfft;
	for(int i = 0; i < nWatched; ++i) {
		if(chan[i].size() != inLen)
			chan[i] = chan[i].mid(chan[i].size() - inLen);
	}
	const QVector<float> &iSamples = chan[0];
	const QVector<float> &qSamples = chan[1];

	bool resized = false;
	{
		std::lock_guard<std::mutex> lock(s_genalyzerMutex);

		// Sized for navgMax, not for the frames this cycle happens to have: the
		// staging buffers then hold a full window from the start and the warm-up
		// does not resize once per cycle.
		if(nfft != m_nfft || currentMode != m_lastModeForAxis || navgMax != m_sizedForNavg) {
			report(AcquisitionError::Severity::Info,
			       QStringLiteral("resize: nfft %1 -> %2 navg=%3 mode=%4")
				       .arg(m_nfft)
				       .arg(nfft)
				       .arg(navgMax)
				       .arg(currentMode == FFTMode::Real ? "Real" : "Complex"));
			resizeForNfft(nfft, currentMode, navgMax);
			// nfft, mode or navg changed -> previous gn configs are stale.
			cleanupAutoConfig();
			cleanupFaConfig();
			resized = true;
		}

		// The analysis config carries the frame count the spectrum was built with,
		// so it goes stale while the history fills and averages fewer than navg.
		if(frames != m_configuredFrames) {
			m_configuredFrames = frames;
			cleanupAutoConfig();
			cleanupFaConfig();
		}

		int err = 0;
		if(currentMode == FFTMode::Complex)
			err = runComplexFFT(iSamples, qSamples, frames);
		else
			err = runRealFFT(iSamples, frames);

		if(err != 0) {
			Q_EMIT analysisFailed(QStringLiteral("fft=%1").arg(err));
			return;
		}

		// Publish dB output + frequency axis.
		QVector<float> out(m_outBins);
		for(int i = 0; i < m_outBins; ++i)
			out[i] = static_cast<float>(m_dbBuf[i]);

		store->write(m_outputKey, std::move(out));
		store->write(m_freqKey, m_freqAxis);

		// Analysis is optional.
		if(m_cfg.enabled)
			performAnalysis(currentMode);
	}

	// Outside the gn_* mutex: a settings widget slot reading nfft() or window()
	// takes that same non-recursive mutex, and a direct connection would deadlock.
	if(resized) {
		// No re-claim here: the claim is navg chunks and a derived nfft does not
		// change how many chunks navg frames span.
		Q_EMIT nfftChanged(nfft);
	}
}

// One copy: the output keys below are fixed, so a second FFT would write the same streams.
static const bool s_genalyzerFftRegistered = BlockRegistry::instance().add({
	.id = QStringLiteral("genalyzer-fft"),
	.kind = BlockType::Processor,
	.label = QStringLiteral("FFT"),
	.maxInstances = 1,
	.atInit = true,
	.make = [](const BlockArgs &a) -> Block * {
		const QString source = QStringLiteral("genalyzer");
		const QString channel = QStringLiteral("spectrum");
		// No inputs: the reader picks them in the block's own settings panel. The rate
		// holds until an input declares one, see process().
		auto *fft = new GenalyzerFFTProcessor(
			a.name, DataKey::withStage(source, channel, QStringLiteral("fft")),
			DataKey::withStage(source, channel, QStringLiteral("freq")),
			static_cast<int>(a.engine->bufferSize()), 2.4e6, GnWindowHann, a.engine);
		fft->setAveragingStore(a.engine->store());
		return fft;
	},
});

} // namespace acq
} // namespace scopy

#include "moc_genalyzerfftprocessor.cpp"
