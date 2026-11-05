#!/bin/bash
#
# Copyright (c) 2026 Analog Devices Inc.
#
# This file is part of Scopy
# (see https://www.github.com/analogdevicesinc/scopy).
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#

#
# Copyright (c) 2026 Analog Devices Inc.
#
# This file is part of Scopy
# (see https://www.github.com/analogdevicesinc/scopy).
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Starts the three dummy Alif E8 boards for the MultiDevice Acq tool:
#   ip:127.0.0.1:30431  Alif E8 no-OS
#   ip:127.0.0.1:30432  Alif E8 Linux
#   ip:127.0.0.1:30433  Alif E8 Zephyr
# Each has adxl345, ad5593r, adxl367 and adt7422. Every channel can be read as an attribute;
# the adxl345 accel_x/y/z can also stream from a buffer at 1 kHz (sine waves of 0.25, 0.5 and
# 1 Hz, one per board).
#
#   ./run_emu.sh        for a Scopy built on libiio v0: serves with iio-emu
#   ./run_emu.sh --v1   for a Scopy built on libiio v1 (e.g. the AppImage): serves with
#                       iiod-emu, which libiio v1 ships. Found as $IIOD_EMU or on PATH.
#                       Neither emulator serves the other libiio version.
#
# Ctrl+C stops them all.
DIR="$(cd "$(dirname "$0")" && pwd)"

V1=0
[ "$1" == "--v1" ] && V1=1

if [ $V1 == 1 ]; then
	IIOD_EMU=${IIOD_EMU:-$(command -v iiod-emu)}
	if [ -z "$IIOD_EMU" ]; then
		echo "iiod-emu not found: set IIOD_EMU to its path" >&2
		exit 1
	fi
	# iiod-emu loops the sample file, so one whole number of periods is enough.
	SAMPLES=4000
else
	# iio-emu consumes the sample file and returns zeros past its end: ~33 min at 1 kHz.
	SAMPLES=2000000
fi

# The emulators may write to the files they serve, so they only ever get fresh copies, one
# folder per board: iiod-emu looks for <device>_buf0.bin next to the XML.
TMP="$(mktemp -d)"
PIDS=()
PORT=30431
K=1
for board in noos linux zephyr; do
	mkdir -p "$TMP/$board"
	cp "$DIR/alif_e8_$board.xml" "$TMP/$board/"
	# 3 interleaved s16 channels (accel x, y, z) at 1 kHz: sines of 0.25 * K Hz.
	python3 -c "
import math, array, sys
k, n = $K, $SAMPLES
data = array.array('h')
for i in range(n):
    a = 2 * math.pi * 0.25 * k * i / 1000
    data.extend((int(800 * math.sin(a)), int(800 * math.cos(a)), int(400 * math.sin(2 * a))))
if sys.byteorder != 'little':
    data.byteswap()
open(sys.argv[1], 'wb').write(data.tobytes())
" "$TMP/$board/adxl345_buf0.bin"
	if [ $V1 == 1 ]; then
		"$IIOD_EMU" -p $PORT "emu:$TMP/$board/alif_e8_$board.xml" &
	else
		iio-emu generic "$TMP/$board/alif_e8_$board.xml" "iio:device0@$TMP/$board/adxl345_buf0.bin" -p $PORT &
	fi
	PIDS+=($!)
	echo "Alif E8 $board -> ip:127.0.0.1:$PORT (pid $!)"
	PORT=$((PORT + 1))
	K=$((K * 2))
done
trap 'kill ${PIDS[*]} 2>/dev/null; rm -rf "$TMP"' EXIT INT TERM
wait
