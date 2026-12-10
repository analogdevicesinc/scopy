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

// ADALM2000 Spectrum Analyzer hardware tests.
// Wiring: none.

evaluateFile("js/testAutomations/common/testFramework.js");

var URI = (typeof scopyDeviceUri !== "undefined" && scopyDeviceUri) ? scopyDeviceUri : "ip:192.168.2.1";
var TOOL = "Spectrum Analyzer";

var MAX_SAMPLE_RATE = 100e6;
var MAX_STOP_HZ = MAX_SAMPLE_RATE / 2;
var MIN_STOP_HZ = 1e3;
var MIN_SPAN_BINS = 10;
var MIN_RATE_HZ = 2 * MIN_STOP_HZ;
var FFT_SIZES = [256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536, 131072, 262144];
var UNIT_NAMES = ["dBFS", "dBV", "dBu", "Vpeak", "Vrms", "V/sqrtHz"];
var AVERAGING_COUNT = 9;
var WINDOW_COUNT = 3;
var MAX_HISTORY = 500;
var MARKER_NONE = 0;
var MARKER_MANUAL = 1;
var MARKER_PEAKS = 2;
var MARKER_HARMONICS = 3;
var DB_RANGE = 200;
var DB_MARGIN = 50;
var DBU_REF_VRMS = 0.7745966692;

var ACQ_TIMEOUT_MS = 15000;
var STOP_TIMEOUT_MS = 5000;
var SETTLE_MIN_MS = 500;

var DEFAULTS = {
	fft_size: 8192,
	start_freq: 0,
	stop_freq: MAX_STOP_HZ,
	sampling_mode: false,
	log_freq: false,
	units: 0,
	top: 0,
	bottom: -DB_RANGE,
	enabled: [true, true],
	averaging: [0, 0],
	history: [10, 10],
	window: [0, 0],
	low_range: [false, false],
	waterfall: false,
	waterfall_channel: 0,
	measurements: false,
	marker_type: MARKER_NONE,
	marker_count: 5,
	marker_delta: false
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

function oversamplingForRate(rate) {
	return clamp(Math.round(MAX_SAMPLE_RATE / rate), 1, oversamplingFor(MIN_STOP_HZ));
}

function minSpanAt(stopHz, fftSize) {
	return MIN_SPAN_BINS * sampleRateFor(stopHz) / fftSize;
}

function expectedStart(start, stop, fftSize) {
	return clamp(clamp(start, 0, MAX_STOP_HZ), 0, stop - minSpanAt(stop, fftSize));
}

function expectedStop(start, stop, fftSize) {
	stop = clamp(stop, 0, MAX_STOP_HZ);
	return clamp(stop, start + minSpanAt(Math.max(stop, start), fftSize), MAX_STOP_HZ);
}

function hzTol(v) {
	return Math.max(1e-6 * Math.abs(v), 1e-3);
}

function expectNear(actual, expected, tol, msg) {
	return TestFramework.assertApproxEqual(Number(actual), expected, tol, msg);
}

function expectEqual(actual, expected, msg) {
	return TestFramework.assertEqual(actual, expected, msg);
}

function expectList(actual, expected, msg) {
	var a = toArray(actual);
	var same = a.length === expected.length;
	for (var i = 0; same && i < expected.length; i++) {
		if (typeof expected[i] === "boolean") {
			same = Boolean(a[i]) === expected[i];
		} else {
			same = Number(a[i]) === expected[i];
		}
	}
	if (same) {
		printToConsole("  ✓ " + msg);
		return true;
	}
	printToConsole("  ✗ " + msg);
	printToConsole("    Expected: [" + expected.join(", ") + "]");
	printToConsole("    Actual: [" + a.join(", ") + "]");
	return false;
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
	return Math.max(SETTLE_MIN_MS, 3000 * spectrum.fft_size / spectrum.sample_rate);
}

function acquire() {
	var chs = enabledChannels();
	if (!stopAndWait()) {
		printToConsole("    the engine did not stop before the acquisition");
		return false;
	}
	spectrum.running = true;
	var fresh = waitFor(function () { return isFresh(chs); }, ACQ_TIMEOUT_MS);
	if (fresh) {
		msleep(settleMs());
	} else {
		printToConsole("    no fresh spectrum within " + ACQ_TIMEOUT_MS + " ms (running=" +
			       spectrum.running + ", sample_rate=" + spectrum.sample_rate +
			       ", fft_size=" + spectrum.fft_size + ")");
	}
	var stopped = stopAndWait();
	if (!stopped) {
		printToConsole("    the engine did not stop after the acquisition");
	}
	return fresh && stopped && isFresh(chs);
}

function fullScaleVolts() {
	spectrum.units = 0;
	spectrum.units = 3;
	var fs = Number(spectrum.top);
	spectrum.units = 1;
	spectrum.units = 0;
	return fs;
}

function applyDefaults() {
	stopAndWait();
	spectrum.sampling_mode = DEFAULTS.sampling_mode;
	spectrum.log_freq = DEFAULTS.log_freq;
	spectrum.fft_size = DEFAULTS.fft_size;
	spectrum.start_freq = DEFAULTS.start_freq;
	spectrum.stop_freq = DEFAULTS.stop_freq;
	spectrum.start_freq = DEFAULTS.start_freq;
	spectrum.enabled = DEFAULTS.enabled;
	spectrum.averaging = DEFAULTS.averaging;
	spectrum.history = DEFAULTS.history;
	spectrum.window = DEFAULTS.window;
	spectrum.low_range = DEFAULTS.low_range;
	spectrum.waterfall = DEFAULTS.waterfall;
	spectrum.waterfall_channel = DEFAULTS.waterfall_channel;
	spectrum.measurements = DEFAULTS.measurements;
	spectrum.marker_type = DEFAULTS.marker_type;
	spectrum.marker_count = DEFAULTS.marker_count;
	spectrum.marker_delta = DEFAULTS.marker_delta;
	spectrum.units = 1;
	spectrum.units = DEFAULTS.units;
}

function checkDefaults() {
	var ok = true;
	ok = expectEqual(spectrum.fft_size, DEFAULTS.fft_size, "fft_size default") && ok;
	ok = expectNear(spectrum.start_freq, DEFAULTS.start_freq, hzTol(0), "start_freq default") && ok;
	ok = expectNear(spectrum.stop_freq, DEFAULTS.stop_freq, hzTol(MAX_STOP_HZ), "stop_freq default") && ok;
	ok = expectNear(spectrum.sample_rate, MAX_SAMPLE_RATE, hzTol(MAX_SAMPLE_RATE),
			"sample_rate follows the default stop") && ok;
	ok = expectEqual(spectrum.sampling_mode, DEFAULTS.sampling_mode, "sampling_mode default") && ok;
	ok = expectEqual(spectrum.log_freq, DEFAULTS.log_freq, "log_freq default") && ok;
	ok = expectEqual(spectrum.units, DEFAULTS.units, "units default") && ok;
	ok = expectNear(spectrum.top, DEFAULTS.top, 1e-9, "top default") && ok;
	ok = expectNear(spectrum.bottom, DEFAULTS.bottom, 1e-9, "bottom default") && ok;
	ok = expectList(spectrum.enabled, DEFAULTS.enabled, "enabled default") && ok;
	ok = expectList(spectrum.averaging, DEFAULTS.averaging, "averaging default") && ok;
	ok = expectList(spectrum.history, DEFAULTS.history, "history default") && ok;
	ok = expectList(spectrum.window, DEFAULTS.window, "window default") && ok;
	ok = expectList(spectrum.low_range, DEFAULTS.low_range, "low_range default") && ok;
	ok = expectEqual(spectrum.waterfall, DEFAULTS.waterfall, "waterfall default") && ok;
	ok = expectEqual(spectrum.waterfall_channel, DEFAULTS.waterfall_channel, "waterfall_channel default") && ok;
	ok = expectEqual(spectrum.measurements, DEFAULTS.measurements, "measurements default") && ok;
	ok = expectEqual(spectrum.marker_type, DEFAULTS.marker_type, "marker_type default") && ok;
	ok = expectEqual(spectrum.marker_count, DEFAULTS.marker_count, "marker_count default") && ok;
	ok = expectEqual(spectrum.marker_delta, DEFAULTS.marker_delta, "marker_delta default") && ok;
	return ok;
}

function checkSpectrumShape(ch, label) {
	var ok = true;
	var mag = toArray(spectrum.spectrum(ch));
	var f = toArray(spectrum.frequencies(ch));
	var n = spectrum.fft_size / 2 + 1;
	var sr = spectrum.sample_rate;
	var rbw = sr / spectrum.fft_size;
	ok = expectEqual(mag.length, n, label + " spectrum has fft_size/2+1 bins") && ok;
	ok = expectEqual(f.length, mag.length, label + " frequencies and spectrum have the same length") && ok;
	if (f.length === 0 || mag.length === 0) {
		return false;
	}
	var monotonic = true;
	var stepOk = true;
	for (var i = 1; i < f.length; i++) {
		if (!(f[i] > f[i - 1])) {
			monotonic = false;
		}
		if (Math.abs((f[i] - f[i - 1]) - rbw) > 1e-3 * rbw + 8) {
			stepOk = false;
		}
	}
	ok = expectEqual(monotonic, true, label + " frequencies strictly increasing") && ok;
	ok = expectEqual(stepOk, true, label + " bin spacing is sample_rate/fft_size (" + rbw + " Hz)") && ok;
	var finite = true;
	for (var k = 0; k < mag.length; k++) {
		if (!isFinite(mag[k])) {
			finite = false;
			break;
		}
	}
	ok = expectEqual(finite, true, label + " every bin is a finite number") && ok;
	ok = expectNear(f[0], 0, 1e-6, label + " first bin is DC") && ok;
	ok = expectNear(f[f.length - 1], sr / 2, 1e-4 * sr / 2 + 1, label + " last bin is sample_rate/2") && ok;
	ok = TestFramework.assertInRange(spectrum.start_freq, f[0], f[f.length - 1],
					 label + " start_freq inside the frequency axis") && ok;
	ok = TestFramework.assertInRange(spectrum.stop_freq, f[0], f[f.length - 1] + 1e-4 * sr / 2 + 1,
					 label + " stop_freq inside the frequency axis") && ok;
	return ok;
}

TestFramework.init("ADALM2000 Spectrum Analyzer, no wiring (hardware)");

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
TestFramework.runTest("TST.ADALM2000.SA.API_PREFLIGHT", function () {
	try {
		printToConsole("  uri: " + URI + "  device: " + devId);
		if (typeof spectrum === "undefined") {
			return "the spectrum JS global does not exist";
		}
		var methods = ["single", "snapshot", "spectrum", "frequencies", "markers",
			       "setMarkerFrequency", "stepMarker"];
		for (var i = 0; i < methods.length; i++) {
			if (typeof spectrum[methods[i]] !== "function") {
				return "spectrum." + methods[i] + "() is missing -- stale build?";
			}
		}
		if (toArray(spectrum.enabled).length !== 2) {
			return "spectrum.enabled does not have two channels";
		}
		applyDefaults();
		preflightOk = true;
		return true;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.DEFAULTS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		return checkDefaults();
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.RUN_STOP", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		ok = expectEqual(stopAndWait(), true, "stopped before the test") && ok;
		spectrum.running = true;
		ok = expectEqual(waitFor(function () { return spectrum.running; }, STOP_TIMEOUT_MS), true,
				 "running=true starts the engine") && ok;
		ok = expectEqual(waitFor(function () { return isFresh([0, 1]); }, ACQ_TIMEOUT_MS), true,
				 "data arrives on both channels while running") && ok;
		spectrum.running = false;
		ok = expectEqual(waitFor(function () { return !spectrum.running; }, STOP_TIMEOUT_MS), true,
				 "running=false stops the engine") && ok;
		var before = spectrum.spectrum(0).length;
		msleep(500);
		ok = expectEqual(spectrum.spectrum(0).length, before, "the last spectrum is kept after stop") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.SINGLE", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		stopAndWait();
		spectrum.single();
		ok = expectEqual(waitFor(function () { return isFresh([0, 1]); }, ACQ_TIMEOUT_MS), true,
				 "single() produces a spectrum on both channels") && ok;
		ok = expectEqual(waitFor(function () { return !spectrum.running; }, STOP_TIMEOUT_MS), true,
				 "single() stops on its own") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.SPECTRA_BOTH_CHANNELS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		var spans = [[0, MAX_STOP_HZ], [0, 1e6], [1e5, 7e5]];
		for (var s = 0; s < spans.length; s++) {
			spectrum.start_freq = 0;
			spectrum.stop_freq = spans[s][1];
			spectrum.start_freq = spans[s][0];
			var label = "span " + spans[s][0] + ".." + spans[s][1] + " Hz";
			printToConsole("  " + label + ": sample_rate " + spectrum.sample_rate);
			ok = expectNear(spectrum.sample_rate, sampleRateFor(spans[s][1]), hzTol(spectrum.sample_rate),
					label + " sample_rate is the lowest reaching stop") && ok;
			if (!acquire()) {
				ok = false;
				continue;
			}
			for (var ch = 0; ch < 2; ch++) {
				ok = checkSpectrumShape(ch, "CH" + (ch + 1) + " " + label) && ok;
			}
		}
		spectrum.start_freq = DEFAULTS.start_freq;
		spectrum.stop_freq = DEFAULTS.stop_freq;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.FFT_SIZE", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		stopAndWait();
		for (var i = 0; i < FFT_SIZES.length; i++) {
			spectrum.fft_size = FFT_SIZES[i];
			ok = expectEqual(spectrum.fft_size, FFT_SIZES[i], "fft_size = " + FFT_SIZES[i]) && ok;
		}
		spectrum.fft_size = 1024;
		var invalid = [1000, 0, -1, 128, 524288];
		for (var k = 0; k < invalid.length; k++) {
			spectrum.fft_size = invalid[k];
			ok = expectEqual(spectrum.fft_size, 1024, "fft_size = " + invalid[k] + " is ignored") && ok;
		}
		spectrum.stop_freq = 1e6;
		if (acquire()) {
			ok = expectEqual(spectrum.spectrum(0).length, 513, "fft_size 1024 gives 513 bins") && ok;
			ok = checkSpectrumShape(0, "CH1 fft_size 1024") && ok;
		} else {
			ok = false;
		}
		spectrum.fft_size = DEFAULTS.fft_size;
		spectrum.stop_freq = DEFAULTS.stop_freq;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.SPAN_ROUND_TRIP_AND_CLAMP", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		var n = spectrum.fft_size;
		stopAndWait();
		spectrum.start_freq = 0;
		spectrum.stop_freq = MAX_STOP_HZ;

		var steps = [
			{ prop: "stop_freq", value: 1e6, desc: "stop 1 MHz" },
			{ prop: "start_freq", value: 1e5, desc: "start 100 kHz" },
			{ prop: "start_freq", value: 5e6, desc: "start above stop clamps below stop" },
			{ prop: "start_freq", value: 1e5, desc: "start back to 100 kHz" },
			{ prop: "stop_freq", value: 0, desc: "stop below start clamps above start" },
			{ prop: "stop_freq", value: 1e9, desc: "stop above 50 MHz clamps" },
			{ prop: "start_freq", value: -5, desc: "negative start clamps to 0" },
			{ prop: "stop_freq", value: 500, desc: "stop 500 Hz, below the 1 kHz rate floor" }
		];
		for (var i = 0; i < steps.length; i++) {
			var st = steps[i];
			var start = Number(spectrum.start_freq);
			var stop = Number(spectrum.stop_freq);
			if (st.prop === "start_freq") {
				start = expectedStart(st.value, stop, n);
			} else {
				stop = expectedStop(start, st.value, n);
			}
			spectrum[st.prop] = st.value;
			ok = expectNear(spectrum.start_freq, start, hzTol(start), st.desc + ": start_freq") && ok;
			ok = expectNear(spectrum.stop_freq, stop, hzTol(stop), st.desc + ": stop_freq") && ok;
			ok = expectNear(spectrum.sample_rate, sampleRateFor(stop), hzTol(sampleRateFor(stop)),
					st.desc + ": sample_rate follows stop") && ok;
		}
		spectrum.start_freq = DEFAULTS.start_freq;
		spectrum.stop_freq = DEFAULTS.stop_freq;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.SAMPLING_MODE", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		stopAndWait();
		spectrum.start_freq = 0;
		spectrum.stop_freq = 1e6;
		var spanRate = sampleRateFor(1e6);
		spectrum.sampling_mode = true;
		ok = expectEqual(spectrum.sampling_mode, true, "sampling_mode = true") && ok;
		ok = expectNear(spectrum.sample_rate, spanRate, hzTol(spanRate),
				"entering sampling mode keeps the span's rate") && ok;

		var rates = [1e6, 3e6, 1e9, 1, 250e3];
		for (var i = 0; i < rates.length; i++) {
			var want = MAX_SAMPLE_RATE / oversamplingForRate(clamp(rates[i], MIN_RATE_HZ, MAX_SAMPLE_RATE));
			spectrum.sample_rate = rates[i];
			ok = expectNear(spectrum.sample_rate, want, hzTol(want),
					"sample_rate = " + rates[i] + " -> " + want) && ok;
		}

		spectrum.sample_rate = 1e6;
		ok = expectNear(spectrum.start_freq, 0, hzTol(0), "sampling mode leaves start_freq alone") && ok;
		ok = expectNear(spectrum.stop_freq, 1e6, hzTol(1e6), "sampling mode leaves stop_freq alone") && ok;
		if (acquire()) {
			var f = toArray(spectrum.frequencies(0));
			ok = expectNear(f[f.length - 1], 5e5, 1, "sampling at 1 MSPS: last bin is 500 kHz") && ok;
		} else {
			ok = false;
		}

		spectrum.sampling_mode = false;
		ok = expectEqual(spectrum.sampling_mode, false, "sampling_mode = false") && ok;
		ok = expectNear(spectrum.sample_rate, spanRate, hzTol(spanRate),
				"leaving sampling mode returns to the span's rate") && ok;
		spectrum.stop_freq = DEFAULTS.stop_freq;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.LOG_FREQ", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		spectrum.log_freq = true;
		ok = expectEqual(spectrum.log_freq, true, "log_freq = true") && ok;
		if (acquire()) {
			ok = checkSpectrumShape(0, "CH1 log_freq") && ok;
		} else {
			ok = false;
		}
		spectrum.log_freq = false;
		ok = expectEqual(spectrum.log_freq, false, "log_freq = false") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.UNITS_AND_Y_RANGE", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		if (!acquire()) {
			return "no spectrum to read the input full scale from";
		}
		var fs = fullScaleVolts();
		printToConsole("  full scale (Vpeak default top): " + fs + " V");
		ok = TestFramework.assertInRange(fs, 1, 100, "±25 V range full scale is plausible") && ok;
		var vrms = fs / Math.SQRT2;
		var dbvTop = Math.ceil(20 * Math.log10(vrms) / 10) * 10;
		var dbuTop = Math.ceil(20 * Math.log10(vrms / DBU_REF_VRMS) / 10) * 10;
		var expected = [
			{ top: 0, bottom: -DB_RANGE },
			{ top: dbvTop, bottom: dbvTop - DB_RANGE },
			{ top: dbuTop, bottom: dbuTop - DB_RANGE },
			{ top: fs, bottom: 0 },
			{ top: vrms, bottom: 0 },
			{ top: 1, bottom: 1e-9 }
		];
		for (var u = 0; u < UNIT_NAMES.length; u++) {
			spectrum.units = (u + 1) % UNIT_NAMES.length;
			spectrum.units = u;
			ok = expectEqual(spectrum.units, u, "units = " + u + " (" + UNIT_NAMES[u] + ")") && ok;
			ok = expectNear(spectrum.top, expected[u].top, 1e-6 * Math.abs(expected[u].top) + 1e-9,
					UNIT_NAMES[u] + " default top") && ok;
			ok = expectNear(spectrum.bottom, expected[u].bottom,
					1e-6 * Math.abs(expected[u].bottom) + 1e-12, UNIT_NAMES[u] + " default bottom") && ok;
		}

		spectrum.units = 1;
		spectrum.units = 0;
		spectrum.top = -10;
		ok = expectNear(spectrum.top, -10, 1e-9, "dBFS top = -10") && ok;
		spectrum.bottom = -150;
		ok = expectNear(spectrum.bottom, -150, 1e-9, "dBFS bottom = -150") && ok;
		spectrum.top = 1000;
		ok = expectNear(spectrum.top, DB_MARGIN, 1e-9, "dBFS top = 1000 clamps to +" + DB_MARGIN) && ok;
		spectrum.bottom = -1000;
		ok = expectNear(spectrum.bottom, -DB_RANGE - DB_MARGIN, 1e-9,
				"dBFS bottom = -1000 clamps to " + (-DB_RANGE - DB_MARGIN)) && ok;

		spectrum.units = 3;
		spectrum.top = 10 * fs;
		ok = expectNear(spectrum.top, 2 * fs, 1e-6 * fs, "Vpeak top clamps to twice the full scale") && ok;
		spectrum.bottom = -1;
		ok = expectNear(spectrum.bottom, 0, 1e-12, "Vpeak bottom clamps to 0") && ok;

		spectrum.units = 1;
		spectrum.units = 0;
		ok = expectNear(spectrum.top, 0, 1e-9, "changing units restores the default top") && ok;
		ok = expectNear(spectrum.bottom, -DB_RANGE, 1e-9, "changing units restores the default bottom") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.CHANNEL_SETTINGS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		stopAndWait();
		var en = [[true, false], [false, true], [true, true]];
		for (var e = 0; e < en.length; e++) {
			spectrum.enabled = en[e];
			ok = expectList(spectrum.enabled, en[e], "enabled = [" + en[e].join(", ") + "]") && ok;
		}
		for (var a = 0; a < AVERAGING_COUNT; a++) {
			var avg = [a, AVERAGING_COUNT - 1 - a];
			spectrum.averaging = avg;
			ok = expectList(spectrum.averaging, avg, "averaging = [" + avg.join(", ") + "]") && ok;
		}
		spectrum.averaging = DEFAULTS.averaging;

		spectrum.history = [1, 50];
		ok = expectList(spectrum.history, [1, 50], "history = [1, 50]") && ok;
		spectrum.history = [0, 1000];
		ok = expectList(spectrum.history, [1, MAX_HISTORY], "history = [0, 1000] clamps to [1, 500]") && ok;
		spectrum.history = DEFAULTS.history;

		for (var w = 0; w < WINDOW_COUNT; w++) {
			var win = [w, (w + 1) % WINDOW_COUNT];
			spectrum.window = win;
			ok = expectList(spectrum.window, win, "window = [" + win.join(", ") + "]") && ok;
		}
		spectrum.window = DEFAULTS.window;

		var lr = [[true, false], [false, true], [true, true], [false, false]];
		for (var l = 0; l < lr.length; l++) {
			spectrum.low_range = lr[l];
			ok = expectList(spectrum.low_range, lr[l], "low_range = [" + lr[l].join(", ") + "]") && ok;
		}

		if (acquire()) {
			var fsHigh = fullScaleVolts();
			spectrum.low_range = [true, true];
			if (acquire()) {
				var fsLow = fullScaleVolts();
				printToConsole("  full scale: high range " + fsHigh + " V, low range " + fsLow + " V");
				ok = expectEqual(fsLow < fsHigh / 5, true,
						 "low_range shrinks the input full scale the volt units use") && ok;
			} else {
				ok = false;
			}
			spectrum.low_range = DEFAULTS.low_range;
			ok = expectEqual(acquire(), true, "acquires again after returning to the high range") && ok;
		} else {
			ok = false;
		}
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.CHANNEL_ENABLE_DATA", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		var cases = [[true, false], [false, true]];
		for (var c = 0; c < cases.length; c++) {
			spectrum.enabled = cases[c];
			var on = cases[c][0] ? 0 : 1;
			var off = 1 - on;
			if (!acquire()) {
				ok = false;
				continue;
			}
			ok = expectEqual(spectrum.spectrum(on).length > 0, true, "CH" + (on + 1) + " enabled has data") && ok;
			ok = expectEqual(spectrum.spectrum(off).length, 0, "CH" + (off + 1) + " disabled has no spectrum") && ok;
			ok = expectEqual(spectrum.frequencies(off).length, 0,
					 "CH" + (off + 1) + " disabled has no frequencies") && ok;
		}
		spectrum.enabled = [true, true];
		spectrum.running = true;
		waitFor(function () { return spectrum.running; }, STOP_TIMEOUT_MS);
		spectrum.enabled = [false, false];
		ok = expectEqual(waitFor(function () { return !spectrum.running; }, STOP_TIMEOUT_MS), true,
				 "disabling both channels stops the engine") && ok;
		spectrum.enabled = DEFAULTS.enabled;
		ok = expectEqual(acquire(), true, "acquires again with both channels re-enabled") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.WATERFALL_AND_MEASUREMENTS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		stopAndWait();
		spectrum.waterfall = true;
		ok = expectEqual(spectrum.waterfall, true, "waterfall = true") && ok;
		spectrum.waterfall_channel = 1;
		ok = expectEqual(spectrum.waterfall_channel, 1, "waterfall_channel = 1") && ok;
		spectrum.measurements = true;
		ok = expectEqual(spectrum.measurements, true, "measurements = true") && ok;
		ok = expectEqual(acquire(), true, "acquires with the waterfall and measurements on") && ok;
		spectrum.waterfall_channel = 0;
		ok = expectEqual(spectrum.waterfall_channel, 0, "waterfall_channel = 0") && ok;
		spectrum.waterfall = false;
		ok = expectEqual(spectrum.waterfall, false, "waterfall = false") && ok;
		spectrum.measurements = false;
		ok = expectEqual(spectrum.measurements, false, "measurements = false") && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.MARKER_SETTINGS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		for (var t = 0; t <= MARKER_HARMONICS; t++) {
			spectrum.marker_type = t;
			ok = expectEqual(spectrum.marker_type, t, "marker_type = " + t) && ok;
		}
		spectrum.marker_type = MARKER_PEAKS;
		spectrum.marker_type = 7;
		ok = expectEqual(spectrum.marker_type, MARKER_PEAKS, "marker_type = 7 is ignored") && ok;
		spectrum.marker_type = -1;
		ok = expectEqual(spectrum.marker_type, MARKER_PEAKS, "marker_type = -1 is ignored") && ok;

		var counts = [1, 3, 10];
		for (var c = 0; c < counts.length; c++) {
			spectrum.marker_count = counts[c];
			ok = expectEqual(spectrum.marker_count, counts[c], "marker_count = " + counts[c]) && ok;
		}
		spectrum.marker_count = 0;
		ok = expectEqual(spectrum.marker_count, 1, "marker_count = 0 clamps to 1") && ok;
		spectrum.marker_count = 20;
		ok = expectEqual(spectrum.marker_count, 10, "marker_count = 20 clamps to 10") && ok;

		spectrum.marker_delta = true;
		ok = expectEqual(spectrum.marker_delta, true, "marker_delta = true") && ok;
		spectrum.marker_delta = false;
		ok = expectEqual(spectrum.marker_delta, false, "marker_delta = false") && ok;

		spectrum.marker_count = DEFAULTS.marker_count;
		spectrum.marker_type = DEFAULTS.marker_type;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.MARKER_API", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		spectrum.stop_freq = 1e6;
		if (!acquire()) {
			return "no spectrum to put markers on";
		}
		var start = Number(spectrum.start_freq);
		var stop = Number(spectrum.stop_freq);

		spectrum.marker_type = MARKER_NONE;
		ok = expectEqual(toArray(spectrum.markers(0)).length, 0, "marker_type None: no markers") && ok;

		spectrum.marker_count = 5;
		spectrum.marker_type = MARKER_MANUAL;
		var m = toArray(spectrum.markers(0));
		ok = expectEqual(m.length, 5, "Manual: markers(0) has marker_count entries") && ok;
		ok = expectEqual(m.length > 0 ? String(m[0].name) : "", "M1", "Manual: first marker is M1") && ok;
		spectrum.setMarkerFrequency(0, 1, 3e5);
		m = toArray(spectrum.markers(0));
		ok = expectNear(m.length > 1 ? m[1].frequency : NaN, 3e5, 1e-3,
				"setMarkerFrequency(0, 1, 300 kHz) reads back") && ok;
		spectrum.setMarkerFrequency(1, 2, 4e5);
		var m1 = toArray(spectrum.markers(1));
		ok = expectNear(m1.length > 2 ? m1[2].frequency : NaN, 4e5, 1e-3,
				"setMarkerFrequency(1, 2, 400 kHz) reads back") && ok;
		spectrum.setMarkerFrequency(0, 99, 1e5);
		spectrum.setMarkerFrequency(5, 0, 1e5);
		ok = expectEqual(toArray(spectrum.markers(0)).length, 5, "out-of-range marker/channel is ignored") && ok;
		ok = expectEqual(toArray(spectrum.markers(5)).length, 0, "markers(5) is empty") && ok;
		ok = expectEqual(toArray(spectrum.markers(-1)).length, 0, "markers(-1) is empty") && ok;

		ok = expectEqual(spectrum.stepMarker(0, 0, "max"), true, "stepMarker(0, 0, max) finds a peak") && ok;
		m = toArray(spectrum.markers(0));
		var maxHz = m.length > 0 ? Number(m[0].frequency) : NaN;
		ok = TestFramework.assertInRange(maxHz, start, stop, "the highest peak is inside the span") && ok;
		var movedUp = spectrum.stepMarker(0, 0, "higher");
		printToConsole("    stepMarker(higher) from the highest peak returned " + movedUp);
		ok = expectNear(toArray(spectrum.markers(0))[0].frequency, maxHz, 1e-3,
				"stepMarker(higher) from the highest peak stays on it") && ok;
		ok = expectEqual(spectrum.stepMarker(0, 0, "lower"), true, "stepMarker(lower) finds a lower peak") && ok;
		m = toArray(spectrum.markers(0));
		var lowerHz = m.length > 0 ? Number(m[0].frequency) : NaN;
		ok = expectEqual(lowerHz !== maxHz, true, "stepMarker(lower) moved the marker") && ok;
		if (spectrum.stepMarker(0, 0, "right")) {
			ok = expectEqual(Number(toArray(spectrum.markers(0))[0].frequency) > lowerHz, true,
					 "stepMarker(right) moves to a higher frequency") && ok;
		}
		var beforeLeft = Number(toArray(spectrum.markers(0))[0].frequency);
		if (spectrum.stepMarker(0, 0, "left")) {
			ok = expectEqual(Number(toArray(spectrum.markers(0))[0].frequency) < beforeLeft, true,
					 "stepMarker(left) moves to a lower frequency") && ok;
		}
		ok = expectEqual(spectrum.stepMarker(0, 0, "sideways"), false, "an unknown step returns false") && ok;
		ok = expectEqual(spectrum.stepMarker(2, 0, "max"), false, "stepMarker on channel 2 returns false") && ok;
		ok = expectEqual(spectrum.stepMarker(0, 99, "max"), false, "stepMarker on marker 99 returns false") && ok;

		spectrum.marker_count = 3;
		spectrum.marker_type = MARKER_PEAKS;
		var p = toArray(spectrum.markers(0));
		ok = TestFramework.assertInRange(p.length, 1, 3, "Peaks: 1..marker_count markers") && ok;
		var sorted = true;
		for (var i = 0; i < p.length; i++) {
			if (String(p[i].name) !== "P" + (i + 1)) {
				sorted = false;
			}
			if (i > 0 && Number(p[i].value) > Number(p[i - 1].value)) {
				sorted = false;
			}
			if (Number(p[i].frequency) < start || Number(p[i].frequency) > stop) {
				sorted = false;
			}
		}
		ok = expectEqual(sorted, true, "Peaks: named P1.., highest first, inside the span") && ok;

		spectrum.marker_count = 5;
		spectrum.marker_type = MARKER_HARMONICS;
		var h = toArray(spectrum.markers(0));
		ok = TestFramework.assertInRange(h.length, 1, 5, "Harmonics: 1..marker_count markers") && ok;
		ok = expectEqual(h.length > 0 ? String(h[0].name) : "", "F0", "Harmonics: first marker is F0") && ok;

		spectrum.marker_type = DEFAULTS.marker_type;
		spectrum.marker_count = DEFAULTS.marker_count;
		spectrum.stop_freq = DEFAULTS.stop_freq;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.SNAPSHOT", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		var ok = true;
		if (!acquire()) {
			return "no spectrum to snapshot";
		}
		var live = toArray(spectrum.spectrum(0));
		spectrum.snapshot(0);
		spectrum.snapshot(1);
		spectrum.snapshot(5);
		spectrum.snapshot(-1);
		var after = toArray(spectrum.spectrum(0));
		var same = live.length === after.length;
		for (var i = 0; same && i < live.length; i++) {
			same = live[i] === after[i];
		}
		ok = expectEqual(same, true, "snapshot leaves the live spectrum untouched") && ok;
		ok = expectEqual(acquire(), true, "acquires again with two references present") && ok;
		ok = checkSpectrumShape(0, "CH1 after snapshot") && ok;
		printToConsole("  the references are only visible in the GUI: the API has no call to list them");
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.SA.RESTORE_DEFAULTS", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		applyDefaults();
		return checkDefaults();
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

try {
	stopAndWait();
} catch (e) {
	printToConsole("Warning: stop at teardown failed: " + e);
}

scopy.disconnectDevice(devId);

var exitCode = TestFramework.printSummary();
printToConsole("exitCode " + exitCode);
scopy.exit();
