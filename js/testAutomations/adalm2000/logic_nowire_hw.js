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

// ADALM2000 Logic Analyzer hardware tests.
// Wiring: none.

evaluateFile("js/testAutomations/common/testFramework.js");

var URI = (typeof scopyDeviceUri !== "undefined" && scopyDeviceUri) ? scopyDeviceUri : "ip:192.168.2.1";
var LA_TOOL = "Logic Analyzer";
var DIO_TOOL = "Digital I/O";
var CHANNELS = 16;
var TMP_PREFIX = fileIO.getTempPath() + "/scopy_adalm2000_la_nowire_" + Date.now();

var STATIC_WORDS = [0x0000, 0xffff, 0x00ff, 0xff00, 0xa5a5, 0x5a5a, 0x0001, 0x8000];

var ready = false;
var savedNames = [];
var savedColors = [];
var savedHeights = [];
var savedTracks = [];

function hex(v) {
	if (v < 0) {
		return String(v);
	}
	var s = v.toString(16).toUpperCase();
	while (s.length < 4) {
		s = "0" + s;
	}
	return "0x" + s;
}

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

function toArray(seq) {
	var out = [];
	for (var i = 0; i < seq.length; i++) {
		out.push(seq[i]);
	}
	return out;
}

function filled(value) {
	var out = [];
	for (var i = 0; i < CHANNELS; i++) {
		out.push(value);
	}
	return out;
}

function dioReset() {
	dio.setRunning(false);
	dio.setDirectionWord(0x0000);
	dio.setOutputWord(0x0000);
	dio.setGroupDirection(0, false);
	dio.setGroupDirection(1, false);
	dio.setGroupMode(0, false);
	dio.setGroupMode(1, false);
}

function dioDrive(directionWord) {
	dioReset();
	if (!dio.setDirectionWord(directionWord)) {
		return false;
	}
	if (!dio.setRunning(true)) {
		return false;
	}
	msleep(50);
	dio.setPolling(false);
	return true;
}

function dioRelease() {
	dio.setRunning(false);
	dioReset();
}

function logicDefaults() {
	logic.running = false;
	waitFor(function () { return !logic.running; }, 5000);
	logic.trigger_enabled = true;
	logic.trigger_conditions = filled(0);
	logic.trigger_logic = 0;
	logic.external_trigger = false;
	logic.external_source = 0;
	logic.external_condition = 0;
	logic.external_clock = false;
	logic.sample_rate = 1e6;
	logic.buffer_size = 1000;
	logic.plot_window = 1000;
	logic.delay = 0;
	logic.enabled = filled(true);
	logic.show_samples = false;
	logic.show_buffers = false;
	logic.cursors = false;
	logic.decoders = [];
}

function capture(timeoutMs) {
	logic.single();
	if (!logic.running) {
		return "single() did not start the engine (run guard refused -- calibrating?)";
	}
	if (!waitFor(function () { return !logic.running; }, timeoutMs || 10000)) {
		logic.running = false;
		return "the capture did not finish within " + (timeoutMs || 10000) + " ms";
	}
	msleep(100);
	return "";
}

function checkConstant(pin, expected, n) {
	var s = toArray(logic.samples(pin));
	if (s.length !== n) {
		return "pin " + pin + ": " + s.length + " samples, expected " + n;
	}
	var wrong = 0;
	for (var i = 0; i < s.length; i++) {
		if (s[i] !== expected) {
			wrong++;
		}
	}
	if (wrong > 0) {
		return "pin " + pin + ": " + wrong + "/" + n + " samples differ from " + expected;
	}
	return "";
}

function expectEqual(label, got, want) {
	if (got !== want) {
		printToConsole("    " + label + ": expected " + want + ", got " + got);
		return false;
	}
	return true;
}

function expectNear(label, got, want, tol) {
	if (Math.abs(got - want) > tol) {
		printToConsole("    " + label + ": expected " + want + " +/-" + tol + ", got " + got);
		return false;
	}
	return true;
}

TestFramework.init("ADALM2000 Logic Analyzer (hardware, no wiring)");

var devId = requireHardware(URI);
if (devId === "") {
	printToConsole("ERROR: no device at " + URI + " -- refusing to fall back to an emulator");
	throw new Error("hardware required");
}

if (!waitFor(function () {
	var tools = scopy.getTools();
	return tools.indexOf(LA_TOOL) !== -1 && tools.indexOf(DIO_TOOL) !== -1;
}, 120000)) {
	printToConsole("ERROR: the " + LA_TOOL + " / " + DIO_TOOL + " tool entries never appeared");
	throw new Error("tool entry missing");
}

if (!waitFor(function () { return scopy.getToolBtnState(LA_TOOL) && scopy.getToolBtnState(DIO_TOOL); }, 120000)) {
	printToConsole("ERROR: calibration never completed (run buttons never became visible)");
	throw new Error("calibration timeout");
}

if (!scopy.switchTool(DIO_TOOL)) {
	printToConsole("ERROR: switchTool(" + DIO_TOOL + ") failed");
	throw new Error("switchTool failed");
}
msleep(500);
if (!scopy.switchTool(LA_TOOL)) {
	printToConsole("ERROR: switchTool(" + LA_TOOL + ") failed");
	throw new Error("switchTool failed");
}
msleep(1000);

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.PREFLIGHT", function () {
	try {
		printToConsole("  uri: " + URI + "  device: " + devId);
		printToConsole("  dc_cmd_execution_parallel: " +
			       scopy.getPreferences()["dc_cmd_execution_parallel"]);
		if (typeof logic === "undefined") {
			return "the logic JS global does not exist";
		}
		if (typeof logic.single !== "function" || typeof logic.samples !== "function") {
			return "the logic Q_INVOKABLE surface is missing -- stale build?";
		}
		if (typeof dio === "undefined" || typeof dio.setOutputWord !== "function") {
			return "the dio JS global or its Q_INVOKABLE surface is missing";
		}
		if (!dio.isUsable()) {
			return "the Digital I/O controller reports the digital device as incomplete";
		}
		var locked = toArray(dio.locked);
		for (var p = 0; p < locked.length; p++) {
			if (locked[p]) {
				return "DIO pin " + p + " is locked -- another instrument owns it";
			}
		}
		dioRelease();
		logicDefaults();
		savedNames = toArray(logic.names);
		savedColors = toArray(logic.colors);
		savedHeights = toArray(logic.trace_heights);
		savedTracks = toArray(logic.track_positions);
		printToConsole("  names: " + savedNames.join(", "));
		ready = true;
		return true;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.SINGLE_FILLS_EVERY_CHANNEL", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.sample_rate = 1e6;
		logic.buffer_size = 1000;
		var err = capture();
		if (err !== "") {
			return err;
		}
		var ok = expectNear("sample_rate after capture", logic.sample_rate, 1e6, 1.0);
		for (var pin = 0; pin < CHANNELS; pin++) {
			ok = expectEqual("pin " + pin + " sample count", logic.samples(pin).length, 1000) && ok;
		}
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.DISABLED_CHANNEL_EMPTY", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var en = filled(true);
		en[3] = false;
		logic.enabled = en;
		var ok = expectEqual("enabled[3]", toArray(logic.enabled)[3], false);
		var err = capture();
		if (err !== "") {
			logicDefaults();
			return err;
		}
		ok = expectEqual("disabled pin 3 sample count", logic.samples(3).length, 0) && ok;
		ok = expectEqual("enabled pin 4 sample count", logic.samples(4).length, 1000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.STATIC_LEVELS_READBACK", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		if (!dioDrive(0xffff)) {
			dioRelease();
			return "the DIO tool did not take direction 0xFFFF / setRunning(true)";
		}
		var ok = true;
		for (var i = 0; i < STATIC_WORDS.length; i++) {
			var w = STATIC_WORDS[i];
			if (!dio.setOutputWord(w)) {
				printToConsole("    setOutputWord(" + hex(w) + ") returned false");
				ok = false;
				continue;
			}
			ok = expectEqual("dio.outputWord() after " + hex(w), dio.outputWord(), w) && ok;
			msleep(20);
			var err = capture();
			if (err !== "") {
				printToConsole("    " + hex(w) + ": " + err);
				ok = false;
				continue;
			}
			for (var pin = 0; pin < CHANNELS; pin++) {
				var m = checkConstant(pin, (w >> pin) & 1, 1000);
				if (m !== "") {
					printToConsole("    word " + hex(w) + ", " + m);
					ok = false;
				}
			}
		}
		dioRelease();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		dioRelease();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.SAMPLE_RATE_ROUNDTRIP_CLAMP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		var rates = [100e3, 10e6, 1e6];
		for (var i = 0; i < rates.length; i++) {
			logic.sample_rate = rates[i];
			ok = expectNear("sample_rate set " + rates[i], logic.sample_rate, rates[i], 1.0) && ok;
		}
		logic.sample_rate = 200e6;
		ok = expectNear("sample_rate clamp high", logic.sample_rate, 100e6, 1.0) && ok;
		logic.sample_rate = 0;
		ok = expectNear("sample_rate clamp low", logic.sample_rate, 1, 0.001) && ok;
		logic.sample_rate = 10e6;
		var err = capture();
		if (err !== "") {
			logicDefaults();
			return err;
		}
		msleep(200);
		ok = expectNear("sample_rate after a 10 MHz capture", logic.sample_rate, 10e6, 1.0) && ok;
		ok = expectEqual("pin 0 sample count at 10 MHz", logic.samples(0).length, 1000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.BUFFER_SIZE_ROUNDTRIP_CLAMP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		logic.buffer_size = 2000;
		ok = expectEqual("buffer_size 2000", logic.buffer_size, 2000) && ok;
		ok = expectEqual("plot_window follows the buffer", logic.plot_window, 2000) && ok;
		logic.buffer_size = 50;
		ok = expectEqual("buffer_size clamp low", logic.buffer_size, 100) && ok;
		logic.buffer_size = 5000000;
		ok = expectEqual("buffer_size clamp high", logic.buffer_size, 4194304) && ok;
		logic.buffer_size = 2000;
		var err = capture();
		if (err !== "") {
			logicDefaults();
			return err;
		}
		ok = expectEqual("pin 0 sample count for a 2000 buffer", logic.samples(0).length, 2000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.PLOT_WINDOW_ROUNDTRIP_CLAMP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		logic.plot_window = 500;
		ok = expectEqual("plot_window clamped to the buffer", logic.plot_window, 1000) && ok;
		logic.plot_window = 3000;
		ok = expectEqual("plot_window 3000", logic.plot_window, 3000) && ok;
		logic.plot_window = 134217728;
		ok = expectEqual("plot_window clamp high", logic.plot_window, 67108864) && ok;
		logic.plot_window = 1000;
		ok = expectEqual("plot_window back to 1000", logic.plot_window, 1000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.WIDE_WINDOW_STREAMS", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.buffer_size = 1000;
		logic.plot_window = 5000;
		logic.show_buffers = true;
		var ok = expectEqual("plot_window 5000", logic.plot_window, 5000);
		var err = capture(15000);
		if (err !== "") {
			logicDefaults();
			return err;
		}
		ok = expectEqual("pin 0 sample count over a 5000 window", logic.samples(0).length, 5000) && ok;
		ok = expectEqual("pin 15 sample count over a 5000 window", logic.samples(15).length, 5000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.DELAY_CLAMP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		logic.buffer_size = 10000;
		logic.delay = -9000;
		ok = expectEqual("delay clamp at the hardware minimum", logic.delay, -8192) && ok;
		logic.buffer_size = 5000;
		ok = expectEqual("plot_window follows the buffer", logic.plot_window, 5000) && ok;
		logic.delay = -8192;
		ok = expectEqual("delay clamp at -buffer_size", logic.delay, -5000) && ok;
		var err = capture();
		if (err !== "") {
			logicDefaults();
			return err;
		}
		ok = expectEqual("pin 0 sample count at delay -5000", logic.samples(0).length, 5000) && ok;
		logic.delay = 100;
		ok = expectEqual("delay 100", logic.delay, 100) && ok;
		err = capture();
		if (err !== "") {
			logicDefaults();
			return err;
		}
		ok = expectEqual("pin 0 sample count at delay 100", logic.samples(0).length, 5000) && ok;
		logic.delay = 9000;
		ok = expectEqual("delay clamp high", logic.delay, 8191) && ok;
		logic.delay = -5000;
		logic.buffer_size = 1000;
		ok = expectEqual("delay re-clamped by a smaller buffer", logic.delay, -1000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.DELAY_SURVIVES_BUFFER_CHANGE", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.delay = 300;
		logic.buffer_size = 2000;
		var ok = expectEqual("delay after a buffer change", logic.delay, 300);
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.DELAY_TIME_OFFSET", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		var cases = [300, -500];
		for (var i = 0; i < cases.length; i++) {
			logic.delay = cases[i];
			var err = capture();
			if (err !== "") {
				logicDefaults();
				return err;
			}
			var path = TMP_PREFIX + "_delay" + i + ".csv";
			if (!logic.exportData(path)) {
				printToConsole("    exportData(" + path + ") returned false");
				ok = false;
				continue;
			}
			var lines = fileIO.readAll(path).split("\n");
			if (lines.length < 2) {
				printToConsole("    " + path + " has no data row");
				ok = false;
				continue;
			}
			var t0 = parseFloat(lines[1].split(",")[0]);
			ok = expectNear("first sample time at delay " + cases[i], t0, cases[i] / 1e6, 1e-9) && ok;
		}
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.TRIGGER_SETTINGS_ROUNDTRIP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;

		logic.trigger_enabled = false;
		ok = expectEqual("trigger_enabled false", logic.trigger_enabled, false) && ok;
		logic.trigger_enabled = true;
		ok = expectEqual("trigger_enabled true", logic.trigger_enabled, true) && ok;

		var want = [];
		for (var p = 0; p < CHANNELS; p++) {
			want.push(p % 6);
		}
		logic.trigger_conditions = want;
		var got = toArray(logic.trigger_conditions);
		for (p = 0; p < CHANNELS; p++) {
			ok = expectEqual("trigger_conditions[" + p + "]", got[p], want[p]) && ok;
		}
		var bad = want.slice();
		bad[0] = 9;
		bad[1] = -1;
		logic.trigger_conditions = bad;
		got = toArray(logic.trigger_conditions);
		ok = expectEqual("out-of-range condition 9 ignored", got[0], want[0]) && ok;
		ok = expectEqual("out-of-range condition -1 ignored", got[1], want[1]) && ok;
		logic.trigger_conditions = filled(0);

		logic.trigger_logic = 1;
		ok = expectEqual("trigger_logic AND", logic.trigger_logic, 1) && ok;
		logic.trigger_logic = 0;
		ok = expectEqual("trigger_logic OR", logic.trigger_logic, 0) && ok;

		logic.external_trigger = true;
		var ext = logic.external_trigger;
		printToConsole("    external_trigger after enabling: " + ext +
			       (ext ? "" : " (firmware without external trigger -- the setter is a no-op)"));
		logic.external_trigger = false;
		ok = expectEqual("external_trigger false", logic.external_trigger, false) && ok;

		logic.external_source = 1;
		ok = expectEqual("external_source Oscilloscope", logic.external_source, 1) && ok;
		logic.external_source = 0;
		ok = expectEqual("external_source Trigger In", logic.external_source, 0) && ok;

		for (var c = 0; c < 6; c++) {
			logic.external_condition = c;
			ok = expectEqual("external_condition " + c, logic.external_condition, c) && ok;
		}
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.EXPORT_CSV", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var word = 0xa5a5;
		if (!dioDrive(0xffff) || !dio.setOutputWord(word)) {
			dioRelease();
			return "the DIO tool did not drive " + hex(word);
		}
		msleep(20);
		var err = capture();
		dioRelease();
		if (err !== "") {
			return err;
		}
		var path = TMP_PREFIX + ".csv";
		if (!logic.exportData(path)) {
			return "exportData(" + path + ") returned false";
		}
		var text = fileIO.readAll(path);
		if (text === "") {
			return "could not read " + path + " back";
		}
		var lines = text.split("\n");
		var header = lines[0];
		printToConsole("    header: " + header.substring(0, 60) + "...");
		var ok = true;
		if (header.replace(/"/g, "").indexOf("Time (s),DIO 0,DIO 1") !== 0) {
			printToConsole("    the header does not start with Time (s),DIO 0,DIO 1");
			ok = false;
		}
		if (header.indexOf("\"") !== -1) {
			printToConsole("    note: channel names in the header are quoted");
		}
		var rows = 0;
		var wrong = 0;
		for (var i = 1; i < lines.length; i++) {
			if (lines[i] === "") {
				continue;
			}
			rows++;
			var f = lines[i].split(",");
			if (f.length !== CHANNELS + 1) {
				wrong++;
				continue;
			}
			for (var pin = 0; pin < CHANNELS; pin++) {
				if (parseInt(f[pin + 1], 10) !== ((word >> pin) & 1)) {
					wrong++;
					break;
				}
			}
		}
		printToConsole("    data rows: " + rows);
		ok = (rows > 0 && rows <= 1000) && ok;
		ok = expectEqual("rows disagreeing with " + hex(word), wrong, 0) && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		dioRelease();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.EXPORT_VCD", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var err = capture();
		if (err !== "") {
			return err;
		}
		var path = TMP_PREFIX + ".vcd";
		if (!logic.exportData(path)) {
			return "exportData(" + path + ") returned false";
		}
		var text = fileIO.readAll(path);
		if (text === "") {
			return "could not read " + path + " back";
		}
		var ok = true;
		if (text.indexOf("$var wire 1 ! DIO_0 $end") === -1) {
			printToConsole("    missing \"$var wire 1 ! DIO_0 $end\"");
			ok = false;
		}
		if (text.indexOf("$enddefinitions $end\n#0 ") === -1) {
			printToConsole("    missing the #0 initial values after $enddefinitions");
			ok = false;
		}
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.CHANNEL_SETTINGS_ROUNDTRIP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;

		var names = savedNames.slice();
		names[1] = "CLK";
		names[2] = "";
		logic.names = names;
		var gotNames = toArray(logic.names);
		ok = expectEqual("names[1]", gotNames[1], "CLK") && ok;
		ok = expectEqual("empty name falls back to the default", gotNames[2], "DIO 2") && ok;
		logic.names = savedNames;
		ok = expectEqual("names restored", toArray(logic.names).join("|"), savedNames.join("|")) && ok;

		var colors = savedColors.slice();
		colors[2] = "#123456";
		logic.colors = colors;
		ok = expectEqual("colors[2]", toArray(logic.colors)[2], "#123456") && ok;
		logic.colors = savedColors;

		var heights = savedHeights.slice();
		heights[3] = 40;
		heights[4] = 5;
		heights[5] = 200;
		logic.trace_heights = heights;
		var gotHeights = toArray(logic.trace_heights);
		ok = expectEqual("trace_heights[3]", gotHeights[3], 40) && ok;
		ok = expectEqual("trace_heights clamp low", gotHeights[4], 10) && ok;
		ok = expectEqual("trace_heights clamp high", gotHeights[5], 100) && ok;
		logic.trace_heights = savedHeights;

		var en = filled(true);
		en[7] = false;
		en[12] = false;
		logic.enabled = en;
		var gotEn = toArray(logic.enabled);
		for (var p = 0; p < CHANNELS; p++) {
			ok = expectEqual("enabled[" + p + "]", gotEn[p], en[p]) && ok;
		}
		logic.enabled = filled(true);
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.VIEW_SETTINGS_ROUNDTRIP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var ok = true;
		logic.show_samples = true;
		ok = expectEqual("show_samples true", logic.show_samples, true) && ok;
		logic.show_samples = false;
		ok = expectEqual("show_samples false", logic.show_samples, false) && ok;
		logic.show_buffers = true;
		ok = expectEqual("show_buffers true", logic.show_buffers, true) && ok;
		logic.show_buffers = false;
		ok = expectEqual("show_buffers false", logic.show_buffers, false) && ok;
		logic.cursors = true;
		ok = expectEqual("cursors true", logic.cursors, true) && ok;
		logic.cursor_positions = [-1e-6, 2e-6];
		var pos = toArray(logic.cursor_positions);
		ok = expectEqual("cursor_positions length", pos.length, 2) && ok;
		ok = expectNear("cursor_positions[0]", pos[0], -1e-6, 1e-12) && ok;
		ok = expectNear("cursor_positions[1]", pos[1], 2e-6, 1e-12) && ok;
		logic.cursors = false;
		ok = expectEqual("cursors false", logic.cursors, false) && ok;
		var tracks = savedTracks.slice();
		tracks[0] = 100;
		logic.track_positions = tracks;
		ok = expectEqual("track_positions[0]", toArray(logic.track_positions)[0], 100) && ok;
		logic.track_positions = savedTracks;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.EXTERNAL_CLOCK_ROUNDTRIP", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.external_clock = true;
		var on = logic.external_clock;
		printToConsole("    external_clock after enabling: " + on +
			       (on ? "" : " (firmware without external clock -- the setter is a no-op)"));
		logic.external_clock = false;
		return expectEqual("external_clock false", logic.external_clock, false);
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.RUNNING_PROPERTY", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.running = true;
		var ok = expectEqual("running after running=true", logic.running, true);
		msleep(500);
		ok = expectEqual("pin 0 sample count while running", logic.samples(0).length, 1000) && ok;
		logic.running = false;
		ok = waitFor(function () { return !logic.running; }, 5000) && ok;
		ok = expectEqual("running after running=false", logic.running, false) && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.SINGLE_WHILE_RUNNING_STOPS", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		logic.trigger_enabled = false;
		logic.running = true;
		if (!waitFor(function () { return logic.running; }, 5000)) {
			logicDefaults();
			return "running=true did not start the engine";
		}
		msleep(300);
		logic.single();
		var stopped = waitFor(function () { return !logic.running; }, 5000);
		var ok = expectEqual("stopped after single() while running", stopped, true);
		ok = expectEqual("pin 0 sample count", logic.samples(0).length, 1000) && ok;
		logicDefaults();
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.DECODER_SMOKE", function () {
	if (!ready) {
		return "SKIP";
	}
	try {
		logicDefaults();
		var uid = logic.addDecoder("uart");
		if (uid === "") {
			printToConsole("    addDecoder(\"uart\") returned an empty uid -- no sigrok decoders?");
			return "SKIP";
		}
		printToConsole("    uid: " + uid);
		var ok = true;
		ok = expectEqual("setDecoderChannel rx -> 0", logic.setDecoderChannel(uid, "rx", 0), true) && ok;
		ok = expectEqual("setDecoderOption baudrate", logic.setDecoderOption(uid, "baudrate", "9600"), true) && ok;
		ok = expectEqual("setDecoderChannel on an unknown uid", logic.setDecoderChannel("nope", "rx", 0), false) && ok;
		var saved = toArray(logic.decoders);
		ok = expectEqual("decoders count", saved.length, 1) && ok;
		if (saved.length === 1) {
			printToConsole("    decoders[0]: " + saved[0]);
			ok = expectEqual("decoders[0] has rx on pin 0", saved[0].indexOf("\"channels\":{\"rx\":0}") !== -1, true) && ok;
			ok = expectEqual("decoders[0] has baudrate 9600", saved[0].indexOf("\"baudrate\":\"9600\"") !== -1, true) && ok;
		}
		var err = capture();
		if (err !== "") {
			logic.removeDecoder(uid);
			return err;
		}
		var anns = logic.annotations(uid);
		ok = expectEqual("annotations() returns a list", typeof anns.length, "number") && ok;
		printToConsole("    annotations on static pins: " + anns.length);
		ok = expectEqual("annotations() for an unknown uid", logic.annotations("nope").length, 0) && ok;
		logic.removeDecoder(uid);
		ok = expectEqual("decoders empty after removeDecoder",
				 waitFor(function () { return logic.decoders.length === 0; }, 2000), true) && ok;
		return ok;
	} catch (e) {
		printToConsole("  Error: " + e);
		logic.decoders = [];
		return false;
	}
});

printToConsole("Restoring the logic analyzer defaults and releasing the pins");
try {
	logicDefaults();
	if (savedNames.length === CHANNELS) {
		logic.names = savedNames;
		logic.colors = savedColors;
		logic.trace_heights = savedHeights;
		logic.track_positions = savedTracks;
	}
	dioRelease();
} catch (e) {
	printToConsole("Warning: restore at teardown failed: " + e);
}

scopy.disconnectDevice(devId);

var exitCode = TestFramework.printSummary();
printToConsole("exitCode " + exitCode);
scopy.exit();
