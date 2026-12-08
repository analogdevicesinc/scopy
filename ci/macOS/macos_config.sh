#!/bin/bash

STAGING_AREA=$PWD/staging
STAGING_AREA_DEPS=$STAGING_AREA/dependencies
REPO_SRC=$(git rev-parse --show-toplevel)
BUILDDIR=$REPO_SRC/build
JOBS=-j8

# Qt6 via aqtinstall (clang_64 universal binary)
QT_VERSION=6.12.1
AQT_VERSION=3.3.0
QT_INSTALL_LOCATION=$HOME/Qt
QT=$QT_INSTALL_LOCATION/$QT_VERSION/macos
QT_PATH=$QT/bin
QMAKE_BIN=$QT_PATH/qmake6

export PATH="${QT_PATH}:$PATH"
export LD_LIBRARY_PATH="$LD_LIBRARY_PATH;$STAGING_AREA_DEPS;$STAGING_AREA_DEPS/lib"

LIBSERIALPORT_BRANCH=master
# libiio API Scopy is built against: 1 (default) or 0. Each CI job builds its dependencies from source, so only
# the selected libiio and the libraries built on it are built - no separate v0 prefix is needed.
SCOPY_LIBIIO_VERSION=${SCOPY_LIBIIO_VERSION:-1}
LIBIIO_VERSION=v1.0.0
LIBIIO_V0_VERSION=v0.26
LIBAD9361_BRANCH=main
LIBAD9361_V0_BRANCH=libad9361-iio-v0
LIBAD9166_BRANCH=libad9166-iio-v0
LIBM2K_BRANCH=libiio-v1
LIBM2K_V0_BRANCH=main
QWT_BRANCH=qwt-multiaxes-updated
LIBTINYIIOD_BRANCH=master
KDDOCK_BRANCH=v2.4.1
ECM_BRANCH=v6.20.0
KARCHIVE_BRANCH=v6.20.0
GENALYZER_BRANCH=main
QCORO_BRANCH=v0.13.0
LIBSIGROKDECODE_BRANCH=master
LIBSIGROK_BRANCH=master
SIGROKCLI_BRANCH=master
