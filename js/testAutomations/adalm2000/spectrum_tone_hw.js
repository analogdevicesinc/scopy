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
 */

// ADALM2000 Spectrum Analyzer hardware tone tests, ported from m2k/spectrumAnalyzer/sa_loopback.js.
// Wiring: W1 -> 1+, W2 -> 2+, 1- and 2- -> GND.
// Stimulus: an external Signal Generator on the same board, W1 = TONE1_HZ and W2 = TONE2_HZ sine at TONE_VPP.

evaluateFile("js/testAutomations/common/testFramework.js");

var TONE1_HZ = 1000;
var TONE2_HZ = 10000;
var TONE_VPP = 2.0;

var URI = (typeof scopyDeviceUri !== "undefined" && scopyDeviceUri) ? scopyDeviceUri : "ip:192.168.2.1";
var TOOL = "Spectrum Analyzer";

var TONES = [TONE1_HZ, TONE2_HZ];
var MAX_SAMPLE_RATE = 100e6;
var MAX_STOP_HZ = MAX_SAMPLE_RATE / 2;
var MIN_STOP_HZ = 1e3;
var FFT_SIZES = [256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536, 131072, 262144];
var UNIT_NAMES = ["dBFS", "dBV", "dBu", "Vpeak", "Vrms", "V/sqrtHz"];
var AVG_SAMPLE = 0;
var AVG_PEAK_HOLD_CONTINUOUS = 1;
var AVG_MIN_HOLD_CONTINUOUS = 3;
var WINDOW_BLACKMAN_HARRIS = 1;
var ENBW_BLACKMAN_HARRIS = 2.0044;
var MARKER_NONE = 0;
var MARKER_MANUAL = 1;
var MARKER_PEAKS = 2;
var MARKER_HARMONICS = 3;
var DBU_REF_VRMS = 0.7745966692;

var MIN_TONE_BINS = 10;
var DC_GUARD_BINS = 5;
var TONE_SNR_DB = 30;
var LEVEL_TOL_DB = 1.5;
var LEVEL_TOL_REL = 0.2;
var HOLD_MARGIN_DB = 1;
var HOLD_EPS_DB = 1e-3;

var ACQ_TIMEOUT_MS = 15000;
var STOP_TIMEOUT_MS = 5000;
var SETTLE_MIN_MS = 1000;
var HOLD_MS = 2000;

var LEGACY_SINGLE_ROWS = [
	{ stop: 50000, rbw: 12.21, desc: "500Hz" },
	{ stop: 50000, rbw: 12.21, desc: "1kHz" },
	{ stop: 50000, rbw: 12.21, desc: "7.5kHz" },
	{ stop: 200000, rbw: 12.21, desc: "100kHz" },
	{ stop: 500000, rbw: 30.52, desc: "250kHz" },
	{ stop: 1000000, rbw: 61.04, desc: "500kHz" },
	{ stop: 1600000, rbw: 98.44, desc: "800kHz" },
	{ stop: 2000000, rbw: 122.07, desc: "1MHz" },
	{ stop: 10000000, rbw: 610.35, desc: "5MHz" },
	{ stop: 20000000, rbw: 1530, desc: "10MHz" },
	{ stop: 50000000, rbw: 3050, desc: "20MHz" }
];

var LEGACY_DUAL_ROWS = [
	{ stop: 50000, rbw: 12.21, desc: "100Hz/300Hz" },
	{ stop: 50000, rbw: 12.21, desc: "200Hz/600Hz" },
	{ stop: 50000, rbw: 12.21, desc: "300Hz/700Hz" },
	{ stop: 50000, rbw: 12.21, desc: "4kHz/7kHz" },
	{ stop: 50000, rbw: 12.21, desc: "10kHz/15kHz" },
	{ stop: 50000, rbw: 24.41, desc: "25kHz/35kHz" },
	{ stop: 100000, rbw: 61.04, desc: "50kHz/70kHz" }
];

var LEGACY_MARKER_SPAN = { stop: 1000000, rbw: 61.04 };

var DEFAULTS = {
	fft_size: 8192,
	start_freq: 0,
	stop_freq: MAX_STOP_HZ,
	enabled: [true, true],
	averaging: [0, 0],
	history: [10, 10],
	window: [0, 0],
	low_range: [false, false],
	marker_type: MARKER_NONE,
	marker_count: 5
};

var preflightOk = false;

function waitFor(predicate, timeoutMs) {
	var waited = 0;
	while (waited < timeoutMs) {
		if (predicate()) {
			return true;
		}
		msleep(250);
		waited += 250;
	}
	return predicate();
}

function findDevice(uri) {
	var ids = scopy.getDevicesName();
	for (var i = 0; i < ids.length; i++) {
		if (ids[i].indexOf("_" + uri + "_") !== -1) {
			return ids[i];
		}
	}
	return "";
}

function requireHardware(uri) {
	var id = findDevice(uri);
	if (id === "") {
		id = scopy.addDevice(uri, "iio");
	}
	if (id === "") {
		return "";
	}
	scopy.connectDevice(id);
	return id;
}

function toArray(v) {
	var out = [];
	if (v === undefined || v === null) {
		return out;
	}
	for (var i = 0; i < v.length; i++) {
		out.push(v[i]);
	}
	return out;
}

function clamp(v, lo, hi) {
	return Math.min(Math.max(v, lo), hi);
}

function oversamplingFor(stopHz) {
	stopHz = clamp(stopHz, MIN_STOP_HZ, MAX_STOP_HZ);
	return Math.max(1, Math.floor(MAX_SAMPLE_RATE / (2 * stopHz)));
}

function sampleRateFor(stopHz) {
	return MAX_SAMPLE_RATE / oversamplingFor(stopHz);
}

function nearestFft(rate, rbwHz) {
	var best = FFT_SIZES[0];
	for (var i = 1; i < FFT_SIZES.length; i++) {
		if (Math.abs(Math.log(rate / FFT_SIZES[i] / rbwHz)) < Math.abs(Math.log(rate / best / rbwHz))) {
			best = FFT_SIZES[i];
		}
	}
	return best;
}

function fftForTone(rate, rbwHz, toneHz) {
	var n = nearestFft(rate, rbwHz);
	var i = FFT_SIZES.indexOf(n);
	while (rate / FFT_SIZES[i] > toneHz / MIN_TONE_BINS && i < FFT_SIZES.length - 1) {
		i++;
	}
	return (rate / FFT_SIZES[i] <= toneHz / MIN_TONE_BINS) ? FFT_SIZES[i] : 0;
}

function rbw() {
	return spectrum.sample_rate / spectrum.fft_size;
}

function peakTol(toneHz) {
	return Math.max(2 * rbw(), 0.002 * toneHz);
}

function median(values) {
	var s = values.slice().sort(function (a, b) { return a - b; });
	return s.length ? s[Math.floor(s.length / 2)] : NaN;
}

function stopAndWait() {
	spectrum.running = false;
	return waitFor(function () { return !spectrum.running; }, STOP_TIMEOUT_MS);
}

function enabledChannels() {
	var en = toArray(spectrum.enabled);
	var out = [];
	for (var ch = 0; ch < en.length; ch++) {
		if (en[ch]) {
			out.push(ch);
		}
	}
	return out;
}

function isFresh(chs) {
	var n = spectrum.fft_size / 2 + 1;
	var nyq = spectrum.sample_rate / 2;
	for (var i = 0; i < chs.length; i++) {
		var f = spectrum.frequencies(chs[i]);
		if (f.length !== n || Math.abs(f[n - 1] - nyq) > 1e-4 * nyq + 1) {
			return false;
		}
		if (spectrum.spectrum(chs[i]).length !== n) {
			return false;
		}
	}
	return true;
}

function settleMs() {
	return Math.max(SETTLE_MIN_MS, 5000 * spectrum.fft_size / spectrum.sample_rate);
}

function startFresh() {
	var chs = enabledChannels();
	if (!stopAndWait()) {
		printToConsole("    the engine did not stop before the acquisition");
		return false;
	}
	spectrum.running = true;
	if (!waitFor(function () { return isFresh(chs); }, ACQ_TIMEOUT_MS)) {
		printToConsole("    no fresh spectrum within " + ACQ_TIMEOUT_MS + " ms (running=" +
			       spectrum.running + ", sample_rate=" + spectrum.sample_rate +
			       ", fft_size=" + spectrum.fft_size + ")");
		stopAndWait();
		return false;
	}
	return true;
}

function acquire() {
	if (!startFresh()) {
		return false;
	}
	msleep(settleMs());
	if (!stopAndWait()) {
		printToConsole("    the engine did not stop after the acquisition");
		return false;
	}
	return isFresh(enabledChannels());
}

function setupChannels(enabled, averaging) {
	stopAndWait();
	spectrum.enabled = enabled;
	spectrum.averaging = averaging;
	spectrum.window = [WINDOW_BLACKMAN_HARRIS, WINDOW_BLACKMAN_HARRIS];
	spectrum.low_range = [false, false];
	spectrum.sampling_mode = false;
	spectrum.log_freq = false;
	spectrum.units = 1;
	spectrum.units = 0;
}

function configureSpan(startHz, stopHz, fftSize) {
	stopAndWait();
	spectrum.fft_size = fftSize;
	spectrum.start_freq = 0;
	spectrum.stop_freq = stopHz;
	spectrum.start_freq = startHz;
	printToConsole("    span " + spectrum.start_freq + ".." + spectrum.stop_freq + " Hz, fft_size " +
		       spectrum.fft_size + ", sample_rate " + spectrum.sample_rate + ", RBW " + rbw().toFixed(3) + " Hz");
}

function findPeak(data, freqs, loHz, hiHz) {
	var best = -1;
	for (var i = 0; i < data.length && i < freqs.length; i++) {
		if (freqs[i] < loHz || freqs[i] > hiHz) {
			continue;
		}
		if (best < 0 || data[i] > data[best]) {
			best = i;
		}
	}
	if (best < 0) {
		return null;
	}
	return { frequency: Number(freqs[best]), value: Number(data[best]), idx: best };
}

function channelPeak(ch, loHz, hiHz) {
	return findPeak(toArray(spectrum.spectrum(ch)), toArray(spectrum.frequencies(ch)), loHz, hiHz);
}

function globalPeak(ch) {
	return channelPeak(ch, DC_GUARD_BINS * rbw(), Number(spectrum.stop_freq));
}

function checkTonePeak(ch, label) {
	var tone = TONES[ch];
	var p = globalPeak(ch);
	if (!p) {
		printToConsole("  ✗ " + label + ": no spectrum on CH" + (ch + 1));
		return false;
	}
	return TestFramework.assertApproxEqual(p.frequency, tone, peakTol(tone),
					       label + " CH" + (ch + 1) + " peak at " + tone + " Hz (" +
					       p.value.toFixed(2) + " " + UNIT_NAMES[spectrum.units] + ")");
}

function markerList(ch) {
	return toArray(spectrum.markers(ch));
}

function markerHz(ch, idx) {
	var m = markerList(ch);
	return idx < m.length ? Number(m[idx].frequency) : NaN;
}

function markerValue(ch, idx) {
	var m = markerList(ch);
	return idx < m.length ? Number(m[idx].value) : NaN;
}

function fullScaleVolts() {
	spectrum.units = 0;
	spectrum.units = 3;
	var fs = Number(spectrum.top);
	spectrum.units = 1;
	spectrum.units = 0;
	return fs;
}

function expectedLevel(unit, fullScale, rbwHz) {
	var vpk = TONE_VPP / 2;
	var vrms = vpk / Math.SQRT2;
	switch (unit) {
	case 0:
		return 20 * Math.log10(vpk / fullScale);
	case 1:
		return 20 * Math.log10(vrms);
	case 2:
		return 20 * Math.log10(vrms / DBU_REF_VRMS);
	case 3:
		return vpk;
	case 4:
		return vrms;
	default:
		return vrms / Math.sqrt(ENBW_BLACKMAN_HARRIS * rbwHz);
	}
}

function holdCompare(a, b, rising) {
	var bad = 0;
	var moved = 0;
	for (var i = 0; i < a.length && i < b.length; i++) {
		if (rising ? (b[i] < a[i] - HOLD_EPS_DB) : (b[i] > a[i] + HOLD_EPS_DB)) {
			bad++;
		}
		if (b[i] !== a[i]) {
			moved++;
		}
	}
	return { bad: bad, moved: moved, sameLength: a.length === b.length && a.length > 0 };
}

function runHold(ch, mode, label) {
	var ok = true;
	var tone = TONES[ch];
	var avg = [AVG_SAMPLE, AVG_SAMPLE];
	setupChannels([ch === 0, ch === 1], avg);
	if (!acquire()) {
		return false;
	}
	var sample = toArray(spectrum.spectrum(ch));
	var sampleMedian = median(sample);

	avg[ch] = mode;
	spectrum.averaging = avg;
	if (!startFresh()) {
		return false;
	}
	msleep(settleMs());
	var first = toArray(spectrum.spectrum(ch));
	msleep(HOLD_MS);
	var second = toArray(spectrum.spectrum(ch));
	stopAndWait();

	var rising = mode === AVG_PEAK_HOLD_CONTINUOUS;
	var cmp = holdCompare(first, second, rising);
	printToConsole("    " + label + ": " + cmp.moved + " bins moved over " + HOLD_MS + " ms, " + cmp.bad +
		       " moved the wrong way");
	ok = TestFramework.assertEqual(cmp.sameLength && cmp.bad === 0, true,
				       label + ": every bin is " + (rising ? "non-decreasing" : "non-increasing")) && ok;
	var p = findPeak(second, toArray(spectrum.frequencies(ch)), DC_GUARD_BINS * rbw(), Number(spectrum.stop_freq));
	ok = TestFramework.assertApproxEqual(p ? p.frequency : NaN, tone, peakTol(tone),
					     label + ": the held peak is the " + tone + " Hz tone") && ok;
	var holdMedian = median(second);
	printToConsole("    " + label + ": noise median sample " + sampleMedian.toFixed(2) + " dB, held " +
		       holdMedian.toFixed(2) + " dB");
	if (rising) {
		ok = TestFramework.assertEqual(holdMedian > sampleMedian + HOLD_MARGIN_DB, true,
					       label + ": the held noise floor sits above the sampled one") && ok;
	} else {
		ok = TestFramework.assertEqual(holdMedian < sampleMedian - HOLD_MARGIN_DB, true,
					       label + ": the held noise floor sits below the sampled one") && ok;
	}
	spectrum.averaging = [AVG_SAMPLE, AVG_SAMPLE];
	return ok;
}

function runStepSequence(ch) {
	var ok = true;
	var tone = TONES[ch];
	var tol = peakTol(tone);
	var label = "CH" + (ch + 1);
	spectrum.marker_count = 1;
	spectrum.marker_type = MARKER_MANUAL;
	spectrum.setMarkerFrequency(ch, 0, 2.5 * tone);
	ok = TestFramework.assertApproxEqual(markerHz(ch, 0), 2.5 * tone, 1e-3,
					     label + " manual marker placed off the tone") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "max"), true, label + " stepMarker(max)") && ok;
	ok = TestFramework.assertApproxEqual(markerHz(ch, 0), tone, tol, label + " Max lands on the tone") && ok;
	var toneValue = markerValue(ch, 0);
	var movedUp = spectrum.stepMarker(ch, 0, "higher");
	printToConsole("    Up Ampl at the highest peak returned " + movedUp);
	ok = TestFramework.assertApproxEqual(markerHz(ch, 0), tone, tol,
					     label + " Up Ampl at the highest peak leaves the marker on the tone") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "right"), true, label + " stepMarker(right)") && ok;
	ok = TestFramework.assertEqual(markerHz(ch, 0) > tone, true, label + " Peak-> moves above the tone") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "left"), true, label + " stepMarker(left)") && ok;
	ok = TestFramework.assertApproxEqual(markerHz(ch, 0), tone, Math.max(tol, 6 * rbw()),
					     label + " <-Peak returns to the tone") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "max"), true, label + " stepMarker(max) again") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "lower"), true, label + " stepMarker(lower)") && ok;
	var lowerValue = markerValue(ch, 0);
	ok = TestFramework.assertEqual(lowerValue < toneValue, true,
				       label + " Down Ampl moves to a lower peak (" + lowerValue + " < " + toneValue + ")") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "higher"), true, label + " stepMarker(higher)") && ok;
	ok = TestFramework.assertEqual(markerValue(ch, 0) > lowerValue, true,
				       label + " Up Ampl moves to a higher peak") && ok;
	ok = TestFramework.assertEqual(spectrum.stepMarker(ch, 0, "max"), true, label + " stepMarker(max) last") && ok;
	ok = TestFramework.assertApproxEqual(markerHz(ch, 0), tone, tol, label + " Max lands on the tone again") && ok;
	return ok;
}

function runSingleChannelRows(ch) {
	var ok = true;
	var tone = TONES[ch];
	var passed = 0;
	var tested = 0;
	for (var i = 0; i < LEGACY_SINGLE_ROWS.length; i++) {
		var row = LEGACY_SINGLE_ROWS[i];
		var n = fftForTone(sampleRateFor(row.stop), row.rbw, tone);
		printToConsole("  legacy row " + row.desc + " (0.." + row.stop + " Hz, RBW " + row.rbw + " Hz)");
		if (n === 0) {
			printToConsole("    " + tone + " Hz is under " + MIN_TONE_BINS + " bins even at fft_size " +
				       FFT_SIZES[FFT_SIZES.length - 1] + " -- row not resolvable, skipped");
			continue;
		}
		tested++;
		configureSpan(0, row.stop, n);
		if (!acquire()) {
			ok = false;
			continue;
		}
		if (ch === 1 && i === 0) {
			ok = TestFramework.assertEqual(spectrum.spectrum(0).length, 0, "CH1 disabled has no spectrum") && ok;
		}
		var pass = checkTonePeak(ch, "row " + row.desc);
		if (pass) {
			passed++;
		}
		ok = pass && ok;
	}
	printToConsole("  Passed " + passed + "/" + tested + " resolvable rows (" + LEGACY_SINGLE_ROWS.length +
		       " legacy rows)");
	return ok && tested > 0;
}

function applyDefaults() {
	stopAndWait();
	spectrum.sampling_mode = false;
	spectrum.log_freq = false;
	spectrum.fft_size = DEFAULTS.fft_size;
	spectrum.start_freq = DEFAULTS.start_freq;
	spectrum.stop_freq = DEFAULTS.stop_freq;
	spectrum.start_freq = DEFAULTS.start_freq;
	spectrum.enabled = DEFAULTS.enabled;
	spectrum.averaging = DEFAULTS.averaging;
	spectrum.history = DEFAULTS.history;
	spectrum.window = DEFAULTS.window;
	spectrum.low_range = DEFAULTS.low_range;
	spectrum.waterfall = false;
	spectrum.waterfall_channel = 0;
	spectrum.measurements = false;
	spectrum.marker_type = DEFAULTS.marker_type;
	spectrum.marker_count = DEFAULTS.marker_count;
	spectrum.marker_delta = false;
	spectrum.units = 1;
	spectrum.units = 0;
}

TestFramework.init("ADALM2000 Spectrum Analyzer, external tones (hardware)");

var devId = requireHardware(URI);
if (devId === "") {
	printToConsole("ERROR: no device at " + URI + " -- refusing to fall back to an emulator");
	throw new Error("hardware required");
}

if (!waitFor(function () { return scopy.getTools().indexOf(TOOL) !== -1; }, 120000)) {
	printToConsole("ERROR: the " + TOOL + " tool entry never appeared");
	throw new Error("tool entry missing");
}

if (!waitFor(function () { return scopy.getToolBtnState(TOOL); }, 120000)) {
	printToConsole("ERROR: calibration never completed (run button never became visible)");
	throw new Error("calibration timeout");
}

if (!scopy.switchTool(TOOL)) {
	printToConsole("ERROR: switchTool(" + TOOL + ") failed");
	throw new Error("switchTool failed");
}
msleep(1000);

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.TONE_PREFLIGHT", function () {
	try {
		printToConsole("  uri: " + URI + "  device: " + devId);
		printToConsole("  expected stimulus: W1 " + TONE1_HZ + " Hz, W2 " + TONE2_HZ + " Hz, sine " +
			       TONE_VPP + " Vpp, 0 V offset");
		if (typeof spectrum === "undefined") {
			return "the spectrum JS global does not exist";
		}
		if (typeof spectrum.stepMarker !== "function") {
			return "the Q_INVOKABLE surface is missing -- stale build?";
		}
		applyDefaults();
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		configureSpan(0, 50000, fftForTone(sampleRateFor(50000), 12.21, TONE1_HZ));
		if (!acquire()) {
			return "no spectrum on both channels";
		}
		var allPass = true;
		for (var ch = 0; ch < 2; ch++) {
			var p = globalPeak(ch);
			var floor = median(toArray(spectrum.spectrum(ch)));
			if (!p) {
				allPass = false;
				continue;
			}
			printToConsole("  CH" + (ch + 1) + ": peak " + p.frequency + " Hz at " + p.value.toFixed(2) +
				       " dBFS, noise median " + floor.toFixed(2) + " dBFS");
			allPass = TestFramework.assertEqual(p.value > floor + TONE_SNR_DB, true,
							    "CH" + (ch + 1) + " sees a tone " + TONE_SNR_DB +
							    " dB above the noise") && allPass;
			allPass = checkTonePeak(ch, "preflight") && allPass;
		}
		if (!allPass) {
			printToConsole("  ABORT: pre-flight failed -- the tone results that follow would be " +
				       "meaningless, so they are skipped");
			return "no tones at " + TONE1_HZ + "/" + TONE2_HZ + " Hz; check W1->1+, W2->2+, 1-/2- to GND " +
				"and that the external signal generator is running";
		}
		preflightOk = true;
		return true;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.M2K.SA.CHANNEL_1_OPERATION", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		return runSingleChannelRows(0);
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.M2K.SA.CHANNEL_2_OPERATION", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		setupChannels([false, true], [AVG_SAMPLE, AVG_SAMPLE]);
		var ok = runSingleChannelRows(1);
		spectrum.enabled = [true, true];
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.M2K.SA.CHANNEL_1_AND_2_OPERATION", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		printToConsole("  Part 1: Marker function test");
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		configureSpan(0, LEGACY_MARKER_SPAN.stop,
			      fftForTone(sampleRateFor(LEGACY_MARKER_SPAN.stop), LEGACY_MARKER_SPAN.rbw, TONE1_HZ));
		if (!acquire()) {
			return "no spectrum for the marker test";
		}
		spectrum.marker_count = 1;
		spectrum.marker_type = MARKER_PEAKS;
		for (var ch = 0; ch < 2; ch++) {
			ok = TestFramework.assertApproxEqual(markerHz(ch, 0), TONES[ch], peakTol(TONES[ch]),
							     "CH" + (ch + 1) + " peak marker at " + TONES[ch] + " Hz") && ok;
		}
		for (var c = 0; c < 2; c++) {
			ok = runStepSequence(c) && ok;
		}
		spectrum.marker_type = MARKER_NONE;
		ok = TestFramework.assertEqual(markerList(0).length + markerList(1).length, 0,
					       "markers off: no markers left") && ok;

		printToConsole("  Part 2: Dual channel span tests (fixed tones)");
		for (var d = 0; d < LEGACY_DUAL_ROWS.length; d++) {
			var row = LEGACY_DUAL_ROWS[d];
			printToConsole("  legacy row " + row.desc + " (0.." + row.stop + " Hz, RBW " + row.rbw + " Hz)");
			configureSpan(0, row.stop, fftForTone(sampleRateFor(row.stop), row.rbw, TONE1_HZ));
			if (!acquire()) {
				ok = false;
				continue;
			}
			ok = checkTonePeak(0, "row " + row.desc) && ok;
			ok = checkTonePeak(1, "row " + row.desc) && ok;
		}
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.M2K.SA.ADDITIONAL_FEATURES", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		var n = fftForTone(sampleRateFor(LEGACY_MARKER_SPAN.stop), LEGACY_MARKER_SPAN.rbw, TONE1_HZ);

		printToConsole("  Part 1: Peak hold continuous (CH1)");
		setupChannels([true, false], [AVG_SAMPLE, AVG_SAMPLE]);
		configureSpan(0, LEGACY_MARKER_SPAN.stop, n);
		ok = runHold(0, AVG_PEAK_HOLD_CONTINUOUS, "CH1 peak hold") && ok;

		printToConsole("  Part 2: Min hold continuous (CH1)");
		ok = runHold(0, AVG_MIN_HOLD_CONTINUOUS, "CH1 min hold") && ok;

		printToConsole("  Part 3: Repeat on CH2");
		ok = runHold(1, AVG_PEAK_HOLD_CONTINUOUS, "CH2 peak hold") && ok;
		ok = runHold(1, AVG_MIN_HOLD_CONTINUOUS, "CH2 min hold") && ok;

		printToConsole("  Part 4: Harmonic markers on both channels");
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		configureSpan(0, LEGACY_MARKER_SPAN.stop, n);
		if (!acquire()) {
			return false;
		}
		spectrum.marker_count = 5;
		spectrum.marker_type = MARKER_HARMONICS;
		var bins = spectrum.fft_size / 2 + 1;
		for (var ch = 0; ch < 2; ch++) {
			var label = "CH" + (ch + 1);
			var m = markerList(ch);
			ok = TestFramework.assertEqual(m.length, 5, label + " has F0 + 4 harmonic markers") && ok;
			if (m.length === 0) {
				continue;
			}
			ok = TestFramework.assertEqual(String(m[0].name), "F0", label + " first marker is F0") && ok;
			var f0 = Number(m[0].frequency);
			ok = TestFramework.assertApproxEqual(f0, TONES[ch], peakTol(TONES[ch]),
							     label + " F0 lands on the " + TONES[ch] + " Hz fundamental") && ok;
			ok = checkTonePeak(ch, "Part 4") && ok;
			var range = Math.min(Math.floor(Math.log2(bins)), Math.floor(Math.round(f0 / rbw()) / 2));
			for (var h = 2; h <= m.length; h++) {
				ok = TestFramework.assertEqual(String(m[h - 1].name), "H" + h, label + " marker " + h +
							       " is H" + h) && ok;
				ok = TestFramework.assertApproxEqual(Number(m[h - 1].frequency), h * f0, (range + 1) * rbw(),
								     label + " H" + h + " near " + h + " x F0") && ok;
			}
		}
		spectrum.marker_type = MARKER_NONE;
		spectrum.marker_count = DEFAULTS.marker_count;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.M2K.SA.ADDITIONAL_FEATURES_MARKER_TABLE", function () {
	printToConsole("  legacy spectrum.markerTableVisible has no equivalent in the adalm2000 spectrum API");
	return "SKIP";
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.PEAK_LEVEL_UNITS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		configureSpan(0, 50000, fftForTone(sampleRateFor(50000), 12.21, TONE1_HZ));
		if (!acquire()) {
			return "no spectrum to read the input full scale from";
		}
		var fs = fullScaleVolts();
		printToConsole("  input full scale (Vpeak default top): " + fs + " V");
		ok = TestFramework.assertInRange(fs, 1, 100, "±25 V range full scale is plausible") && ok;
		for (var u = 0; u < UNIT_NAMES.length; u++) {
			spectrum.units = (u + 1) % UNIT_NAMES.length;
			spectrum.units = u;
			if (!acquire()) {
				ok = false;
				continue;
			}
			var want = expectedLevel(u, fs, rbw());
			var tol = u <= 2 ? LEVEL_TOL_DB : LEVEL_TOL_REL * want;
			for (var ch = 0; ch < 2; ch++) {
				var p = channelPeak(ch, TONES[ch] / 2, TONES[ch] * 1.5);
				ok = TestFramework.assertApproxEqual(p ? p.value : NaN, want, tol, "CH" + (ch + 1) + " " +
								     TONE_VPP + " Vpp tone in " + UNIT_NAMES[u]) && ok;
			}
		}
		spectrum.units = 1;
		spectrum.units = 0;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.PEAK_FOLLOWS_SPAN", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		setupChannels([true, true], [AVG_SAMPLE, AVG_SAMPLE]);
		spectrum.marker_count = 1;
		spectrum.marker_type = MARKER_PEAKS;
		var spans = [
			{ start: 0, stop: 50000, inView: [true, true] },
			{ start: 500, stop: 15000, inView: [true, true] },
			{ start: 5000, stop: 15000, inView: [false, true] },
			{ start: 0, stop: 200000, inView: [true, true] },
			{ start: 12000, stop: 50000, inView: [false, false] }
		];
		for (var s = 0; s < spans.length; s++) {
			var sp = spans[s];
			var label = "span " + sp.start + ".." + sp.stop;
			configureSpan(sp.start, sp.stop, fftForTone(sampleRateFor(sp.stop), 12.21, TONE1_HZ) || 8192);
			ok = TestFramework.assertApproxEqual(spectrum.sample_rate, sampleRateFor(sp.stop),
							     1e-6 * spectrum.sample_rate,
							     label + ": sample_rate follows stop") && ok;
			if (!acquire()) {
				ok = false;
				continue;
			}
			for (var ch = 0; ch < 2; ch++) {
				var tone = TONES[ch];
				var name = label + " CH" + (ch + 1);
				var p = channelPeak(ch, tone / 2, tone * 1.5);
				ok = TestFramework.assertApproxEqual(p ? p.frequency : NaN, tone, peakTol(tone),
								     name + ": data peak at " + tone + " Hz (bin " +
								     (p ? p.idx : -1) + ")") && ok;
				var mk = markerHz(ch, 0);
				if (sp.inView[ch]) {
					ok = TestFramework.assertApproxEqual(mk, tone, peakTol(tone),
									     name + ": peak marker follows the tone") && ok;
				} else {
					ok = TestFramework.assertInRange(mk, sp.start, sp.stop,
									 name + ": tone out of view, peak marker stays inside the span") && ok;
				}
			}
		}
		spectrum.marker_type = MARKER_NONE;
		spectrum.marker_count = DEFAULTS.marker_count;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.CHANNEL_DISABLE_REMOVES_DATA", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		var cases = [[true, false], [false, true], [true, true]];
		for (var c = 0; c < cases.length; c++) {
			setupChannels(cases[c], [AVG_SAMPLE, AVG_SAMPLE]);
			configureSpan(0, 50000, fftForTone(sampleRateFor(50000), 12.21, TONE1_HZ));
			if (!acquire()) {
				ok = false;
				continue;
			}
			for (var ch = 0; ch < 2; ch++) {
				var label = "enabled [" + cases[c].join(", ") + "] CH" + (ch + 1);
				if (cases[c][ch]) {
					ok = checkTonePeak(ch, label) && ok;
				} else {
					ok = TestFramework.assertEqual(spectrum.spectrum(ch).length, 0,
								       label + " disabled: no spectrum") && ok;
					ok = TestFramework.assertEqual(spectrum.frequencies(ch).length, 0,
								       label + " disabled: no frequencies") && ok;
				}
			}
		}
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

try {
	applyDefaults();
} catch (e) {
	printToConsole("Warning: restoring the defaults at teardown failed: " + e);
}

scopy.disconnectDevice(devId);

var exitCode = TestFramework.printSummary();
printToConsole("exitCode " + exitCode);
scopy.exit();
