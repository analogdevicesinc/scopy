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

# Versions shared by every CI platform. Platform scripts source this file;
# per-platform settings (paths, libiio branches, ...) stay in each platform's config.
# Exact versions only - never a series that floats to the newest patch.

# Qt
QT_VERSION=6.12.1
QT_VERSION_MM=${QT_VERSION%.*}   # 6.12, for download URLs like .../qt/6.12/6.12.1/...
AQT_VERSION=3.3.0                # aqtinstall release; qt3d needs a newer release (IMU disabled until then)

# Qt-dependent libraries built from source
KDDOCK_BRANCH=v2.4.1
ECM_BRANCH=v6.20.0
KARCHIVE_BRANCH=v6.20.0          # build with -DWITH_OPENSSL=OFF
QCORO_BRANCH=v0.13.0
