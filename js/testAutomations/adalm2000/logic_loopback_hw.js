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

// ADALM2000 Logic Analyzer hardware loopback tests.
// Wiring: DIO0-DIO8, DIO1-DIO9, ... DIO7-DIO15.

evaluateFile("js/testAutomations/common/testFramework.js");

var URI = (typeof scopyDeviceUri !== "undefined" && scopyDeviceUri) ? scopyDeviceUri : "ip:192.168.2.1";
var LA_TOOL = "Logic Analyzer";
var DIO_TOOL = "Digital I/O";
var CHANNELS = 16;

var VALUES = [0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x55, 0xaa, 0xff];

var COND_NONE = 0;
var COND_RISING = 1;
var COND_HIGH = 4;

var EDGE_BUFFER = 1000;
var EDGE_DELAY = -500;
var EDGE_TOLERANCE = 16;

var preflightOk = false;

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

function readWordChecked(expected, mask) {
	var w = dio.readInputWord();
	if (w >= 0 && (w & mask) === (expected & mask)) {
		return w;
	}
	msleep(50);
	return dio.readInputWord();
}

function logicDefaults() {
	logic.running = false;
	waitFor(function () { return !logic.running; }, 5000);
	logic.trigger_enabled = true;
	logic.trigger_conditions = filled(COND_NONE);
	logic.trigger_logic = 0;
	logic.external_trigger = false;
	logic.sample_rate = 1e6;
	logic.buffer_size = 1000;
	logic.custom_plot_window = true;
	logic.plot_window = 1000;
	logic.delay = 0;
	logic.enabled = filled(true);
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

function describe(samples) {
	var ones = 0;
	for (var i = 0; i < samples.length; i++) {
		ones += samples[i] === 1 ? 1 : 0;
	}
	return samples.length + " samples, " + ones + " high";
}

function checkConstant(pin, expected, n) {
	var s = toArray(logic.samples(pin));
	if (s.length !== n) {
		return "pin " + pin + ": " + s.length + " samples, expected " + n;
	}
	for (var i = 0; i < s.length; i++) {
		if (s[i] !== expected) {
			return "pin " + pin + ": expected all " + expected + ", got " + describe(s);
		}
	}
	return "";
}

function edges(samples) {
	var out = [];
	for (var i = 1; i < samples.length; i++) {
		if (samples[i] !== samples[i - 1]) {
			out.push({ index: i, rising: samples[i] === 1 });
		}
	}
	return out;
}

TestFramework.init("ADALM2000 Logic Analyzer Loopback (hardware)");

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
msleep(1000);

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.LOOPBACK_WIRING_PREFLIGHT", function () {
	try {
		printToConsole("  uri: " + URI + "  device: " + devId);
		printToConsole("  dc_cmd_execution_parallel: " +
			       scopy.getPreferences()["dc_cmd_execution_parallel"]);
		if (typeof logic === "undefined" || typeof logic.single !== "function") {
			return "the logic JS global or its Q_INVOKABLE surface is missing";
		}
		if (typeof dio === "undefined" || typeof dio.readInputWord !== "function") {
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

		var allPass = true;
		var pattern = [0x00, 0xff, 0x55, 0xaa];
		var i, v, w;

		if (!dioDrive(0x00ff)) {
			dioRelease();
			return "the DIO tool did not take direction 0x00FF / setRunning(true)";
		}
		for (i = 0; i < pattern.length; i++) {
			v = pattern[i];
			dio.setOutputWord(v);
			w = readWordChecked(v << 8, 0xff00);
			var hi = (w >= 0) ? ((w >> 8) & 0xff) : -1;
			if (hi !== v) {
				printToConsole("    forward " + hex(v) + ": pins 8-15 read " + hex(hi));
				allPass = false;
			}
		}
		dioRelease();

		if (!dioDrive(0xff00)) {
			dioRelease();
			return "the DIO tool did not take direction 0xFF00 / setRunning(true)";
		}
		for (i = 0; i < pattern.length; i++) {
			v = pattern[i];
			dio.setOutputWord(v << 8);
			w = readWordChecked(v, 0x00ff);
			var lo = (w >= 0) ? (w & 0xff) : -1;
			if (lo !== v) {
				printToConsole("    reverse " + hex(v) + ": pins 0-7 read " + hex(lo));
				allPass = false;
			}
		}
		dioRelease();

		if (!allPass) {
			printToConsole("  ABORT: pre-flight failed -- the loopback results that follow " +
				       "would be meaningless, so they are skipped");
			return "wiring pre-flight failed; check the DIO0-DIO8 .. DIO7-DIO15 jumpers";
		}

		if (!scopy.switchTool(LA_TOOL)) {
			return "switchTool(" + LA_TOOL + ") failed";
		}
		msleep(1000);
		logicDefaults();
		preflightOk = true;
		printToConsole("  jumpers verified in both directions");
		return true;
	} catch (e) {
		printToConsole("  Error: " + e);
		dioRelease();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.LOOPBACK_GROUP0_TO_GROUP1", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		logicDefaults();
		if (!dioDrive(0x00ff)) {
			dioRelease();
			return "the DIO tool did not take direction 0x00FF / setRunning(true)";
		}
		var allPass = true;
		for (var k = 0; k < VALUES.length; k++) {
			var v = VALUES[k];
			if (!dio.setOutputWord(v)) {
				printToConsole("    setOutputWord(" + hex(v) + ") returned false");
				allPass = false;
				continue;
			}
			msleep(20);
			var err = capture();
			if (err !== "") {
				printToConsole("    " + hex(v) + ": " + err);
				allPass = false;
				continue;
			}
			for (var i = 0; i < 8; i++) {
				var bit = (v >> i) & 1;
				var mIn = checkConstant(8 + i, bit, 1000);
				if (mIn !== "") {
					printToConsole("    drove " + hex(v) + " (pin " + i + "=" + bit + "), " + mIn);
					allPass = false;
				}
				var mOut = checkConstant(i, bit, 1000);
				if (mOut !== "") {
					printToConsole("    drove " + hex(v) + ", output read-back " + mOut);
					allPass = false;
				}
			}
		}
		dioRelease();
		return allPass;
	} catch (e) {
		printToConsole("  Error: " + e);
		dioRelease();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.LOOPBACK_LEVEL_TRIGGER_GATES", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		logicDefaults();
		if (!dioDrive(0x00ff)) {
			dioRelease();
			return "the DIO tool did not take direction 0x00FF / setRunning(true)";
		}
		dio.setOutputWord(0x00);
		msleep(20);

		var cond = filled(COND_NONE);
		cond[8] = COND_HIGH;
		logic.trigger_enabled = true;
		logic.trigger_conditions = cond;
		if (toArray(logic.trigger_conditions)[8] !== COND_HIGH) {
			logicDefaults();
			dioRelease();
			return "trigger_conditions[8] did not take High";
		}

		var allPass = true;
		logic.single();
		msleep(1500);
		if (!logic.running) {
			printToConsole("    the capture completed while pin 8 was low -- the trigger did not gate it");
			allPass = false;
		}
		logic.running = false;
		waitFor(function () { return !logic.running; }, 5000);
		if (logic.samples(8).length !== 0) {
			printToConsole("    pin 8 holds " + logic.samples(8).length + " samples from an untriggered capture");
			allPass = false;
		}

		dio.setOutputWord(0x01);
		msleep(20);
		var err = capture();
		if (err !== "") {
			printToConsole("    pin 8 high: " + err);
			allPass = false;
		} else {
			var m = checkConstant(8, 1, 1000);
			if (m !== "") {
				printToConsole("    pin 8 high: " + m);
				allPass = false;
			}
		}
		logicDefaults();
		dioRelease();
		return allPass;
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		dioRelease();
		return false;
	}
});

// ============================================================================
TestFramework.runTest("TST.ADALM2000.LA.LOOPBACK_RISING_EDGE_TRIGGER", function () {
	if (!preflightOk) {
		return "SKIP";
	}
	try {
		logicDefaults();
		if (!dioDrive(0x00ff)) {
			dioRelease();
			return "the DIO tool did not take direction 0x00FF / setRunning(true)";
		}
		dio.setOutputWord(0x00);
		msleep(20);

		logic.buffer_size = EDGE_BUFFER;
		logic.plot_window = EDGE_BUFFER;
		logic.delay = EDGE_DELAY;
		var cond = filled(COND_NONE);
		cond[8] = COND_RISING;
		logic.trigger_enabled = true;
		logic.trigger_logic = 0;
		logic.trigger_conditions = cond;
		if (logic.delay !== EDGE_DELAY || toArray(logic.trigger_conditions)[8] !== COND_RISING) {
			logicDefaults();
			dioRelease();
			return "the trigger settings did not take (delay " + logic.delay + ")";
		}

		var allPass = true;
		logic.single();
		msleep(500);
		if (!logic.running) {
			logicDefaults();
			dioRelease();
			return "the capture completed before the edge -- the trigger did not arm";
		}
		if (!dio.setPinOutput(0, true)) {
			printToConsole("    setPinOutput(0, true) returned false");
			allPass = false;
		}
		if (!waitFor(function () { return !logic.running; }, 10000)) {
			logic.running = false;
			logicDefaults();
			dioRelease();
			return "the capture did not complete after the rising edge on pin 0 -> pin 8";
		}
		msleep(100);

		var expected = -EDGE_DELAY;
		var pins = [8, 0];
		var where = {};
		for (var k = 0; k < pins.length; k++) {
			var pin = pins[k];
			var s = toArray(logic.samples(pin));
			if (s.length !== EDGE_BUFFER) {
				printToConsole("    pin " + pin + ": " + s.length + " samples, expected " + EDGE_BUFFER);
				allPass = false;
				continue;
			}
			var found = edges(s);
			if (found.length !== 1 || !found[0].rising || s[0] !== 0) {
				printToConsole("    pin " + pin + ": expected one rising edge from low, got " +
					       found.length + " edge(s), first sample " + s[0] + ", " + describe(s));
				allPass = false;
				continue;
			}
			where[pin] = found[0].index;
			printToConsole("    pin " + pin + ": rising edge at sample " + found[0].index +
				       " (trigger position " + expected + ")");
		}
		if (where[8] !== undefined && Math.abs(where[8] - expected) > EDGE_TOLERANCE) {
			printToConsole("    pin 8 edge is " + (where[8] - expected) + " samples from the trigger position");
			allPass = false;
		}
		if (where[8] !== undefined && where[0] !== undefined && Math.abs(where[8] - where[0]) > 2) {
			printToConsole("    pin 0 and pin 8 edges are " + (where[8] - where[0]) + " samples apart");
			allPass = false;
		}
		logicDefaults();
		dioRelease();
		return allPass;
	} catch (e) {
		printToConsole("  Error: " + e);
		logicDefaults();
		dioRelease();
		return false;
	}
});

printToConsole("Restoring the logic analyzer defaults and releasing the pins");
try {
	logicDefaults();
	dioRelease();
} catch (e) {
	printToConsole("Warning: restore at teardown failed: " + e);
}

scopy.disconnectDevice(devId);

var exitCode = TestFramework.printSummary();
printToConsole("exitCode " + exitCode);
scopy.exit();
