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

// Register access on the emulators, for the Register Map tests. Neither emulator checks the values it receives:
// - iio-emu (libiio v0) keeps the raw direct_reg_access text: a register read returns its own address, and a
//   write is never visible;
// - iiod-emu (libiio v1) keeps one register table per device, empty at start: a read of a register that was
//   never written fails (-ENOENT), and a write is kept.
// RegmapEmulator.detect() tells them apart once, after the Register map tool is shown. On hardware it does
// nothing.
var RegmapEmulator = {
    kind: "", // "device", "v0" or "v1"

    // the ADALM-Pluto's values after boot, written on iiod-emu so the tests that read first have values to read
    seedValues: [["0x00", "0x00"], ["0x01", "0x00"], ["0x02", "0xcc"], ["0x03", "0xdc"], ["0x04", "0x03"]],

    detect: function() {
        if (TestFramework.deviceUri.indexOf("ip:127.") !== 0) {
            this.kind = "device";
            return this.kind;
        }
        let devices = regmap.getAvailableDevicesName();
        if (devices.indexOf("ad9361-phy") !== -1) {
            regmap.setDevice("ad9361-phy");
        }
        // iio-emu answers with the address (0x02), iiod-emu with the value just written
        regmap.write("0x02", "0x5a");
        let readback = regmap.readRegister("0x02");
        if (parseInt(readback, 16) === 0x5a) {
            this.kind = "v1";
            printToConsole("Emulator: iiod-emu (libiio v1), register writes are kept");
            for (let i = 0; i < this.seedValues.length; i++) {
                regmap.write(this.seedValues[i][0], this.seedValues[i][1]);
            }
        } else {
            this.kind = "v0";
            printToConsole("Emulator: iio-emu (libiio v0), register writes are not kept");
        }
        return this.kind;
    },

    // false only on iio-emu, where a write can never be read back
    keepsWrites: function() {
        return this.kind !== "v0";
    }
};
