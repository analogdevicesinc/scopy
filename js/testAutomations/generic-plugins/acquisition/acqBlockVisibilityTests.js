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

// Acquisition block visibility: acq.setBlockVisible(), acq.showAllBlocks(), getBlockInfo().visible
// Needs a device the acquisition plugin accepts. Written against an ADALM-Pluto at ip:192.168.2.1;
// change `uri` for another device or an emulator.
// Run: QT_QPA_PLATFORM=offscreen ./scopy --script=<path to this file>

const ENOENT = 2;

let fails = 0;
function check(name, ok) {
    printToConsole((ok ? "PASS " : "FAIL ") + name);
    if (!ok) {
        fails++;
    }
}

function expectErrno(name, errno, fn) {
    try {
        fn();
        check(name + " (did not throw)", false);
    } catch (e) {
        check(name + " (errno " + e.errno + ")", e.errno === errno);
    }
}

const visible = b => acq.getBlockInfo(b).visible;

let uri = "ip:192.168.2.1";
let devID = scopy.addDevice(uri) || scopy.getDevicesName().find(d => d.includes(uri));
scopy.connectDevice(devID);
for (let t = 0; t < 40 && acq.getDevices().length === 0; t++) {
    msleep(250);
}

let blocks = acq.getSources().concat(acq.getProcessors());
check("blocks exist", blocks.length > 0);
check("all visible at start", blocks.every(visible));

let enabledBefore = acq.getBlockInfo("genalyzer-fft").enabled;
check("hide fft", acq.setBlockVisible("genalyzer-fft", false) && !visible("genalyzer-fft"));
check("hide keeps enabled", acq.getBlockInfo("genalyzer-fft").enabled === enabledBefore);
check("other blocks untouched", visible("trigger"));

expectErrno("unknown block", ENOENT, () => acq.setBlockVisible("nope", false));

acq.showAllBlocks();
check("showAllBlocks", blocks.every(visible));

scopy.disconnectDevice(devID);
scopy.exit();
exit(fails ? 1 : 0);
