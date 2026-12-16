#!/bin/bash

# x86_64 Qt6 AppImage Build Script
# ===========================
# Build portable AppImage for x86_64 Linux systems (Qt6)
# Usage: ./x86-64_appimage_process.sh [function_name ...]
#
# This script creates a portable AppImage that includes:
# - Scopy application
# - All required libraries
# - Qt framework
# - Python runtime for decoders
# - IIO emulator
#
# The AppImage can run on most x86_64 Linux distributions
# without requiring installation

set -ex

# Staging configuration
# OFF: Use system libraries where possible
# ON: Use isolated dependency tree
USE_STAGING=OFF

# Determine source directories
SRC_DIR=$(git rev-parse --show-toplevel 2>/dev/null ) || \
SRC_DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && cd ../../ && pwd )
SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

# Shared Qt and Qt-dependent library versions
source "$SRC_DIR/ci/versions.sh"

# CI-specific configuration
if [ "$CI_SCRIPT" == "ON" ]; then
	USE_STAGING=OFF
	SRC_DIR=$GITHUB_WORKSPACE
fi

export APPIMAGE=1

LIBSERIALPORT_BRANCH=master
LIBIIO_VERSION=v1.0.0
LIBIIO_V0_VERSION=v0.26
LIBAD9361_BRANCH=main
LIBAD9361_V0_BRANCH=libad9361-iio-v0
LIBM2K_BRANCH=libiio-v1
LIBM2K_V0_BRANCH=main
SPDLOG_BRANCH=v1.x
VOLK_BRANCH=main
GNURADIO_BRANCH=scopy2-maint-3.10
GRSCOPY_BRANCH=3.10
GRM2K_BRANCH=main
LIBSIGROKDECODE_BRANCH=master
LIBSIGROK_BRANCH=master
SIGROKCLI_BRANCH=master
QWT_BRANCH=qwt-multiaxes-updated
LIBTINYIIOD_BRANCH=master
IIOEMU_BRANCH=main
GENALYZER_BRANCH=main

# Python version detection
if [ -f /etc/os-release ]; then
    . /etc/os-release

    if [ "$ID" = "ubuntu" ]; then
        case "$VERSION_ID" in
            "22.04")
               PYTHON_VERSION=python3.11
                ;;
            "24.04")
                PYTHON_VERSION=python3.12
                ;;
            "26.04")
                PYTHON_VERSION=python3.14
                ;;
            *)
                echo "Running on Ubuntu, but not 22.04/24.04/26.04 (detected: $VERSION_ID)"
                ;;
        esac
    else
        echo "Not running on Ubuntu (detected ID=$ID)"
    fi
else
    echo "/etc/os-release not found. Cannot determine OS."
fi

# Qt is installed using aqtinstall
QT_INSTALL_LOCATION=/opt/Qt
QT=$QT_INSTALL_LOCATION/$QT_VERSION/gcc_64

STAGING_AREA=$SRC_SCRIPT/staging
QMAKE_BIN=$QT/bin/qmake6
CMAKE_BIN=${STAGING_AREA}/cmake/bin/cmake
JOBS=-j14 # Parallel build jobs

# AppImage structure
# =================
APP_DIR_NAME=scopy.AppDir
APP_DIR=$SRC_SCRIPT/$APP_DIR_NAME

# libiio API Scopy is built against: 1 (default) or 0. Same image serves both, see LIBIIO_V0_PREFIX.
SCOPY_LIBIIO_VERSION=${SCOPY_LIBIIO_VERSION:-1}
[ "$SCOPY_LIBIIO_VERSION" == "0" ] && LIBIIO_SUFFIX=-libiio-v0 || LIBIIO_SUFFIX=""

UBUNTU_VERSION_SHORT=$(echo "$VERSION_ID" | tr -d '.')
APP_IMAGE_FOLDER=scopy-qt6-x86_64-appimage-ubuntu${UBUNTU_VERSION_SHORT}${LIBIIO_SUFFIX}

APP_IMAGE_NAME=${APP_IMAGE_FOLDER}.AppImage
APP_IMAGE=$SRC_SCRIPT/$APP_IMAGE_NAME

# Export variables for GitHub Actions (only when GITHUB_ENV file exists on the runner)
[ -f "$GITHUB_ENV" ] && echo "app_image_folder=$APP_IMAGE_FOLDER" >> "$GITHUB_ENV"
[ -f "$GITHUB_ENV" ] && echo "app_image_name=$APP_IMAGE_NAME" >> "$GITHUB_ENV"

# Build status tracking
BUILD_STATUS_FILE=$SRC_SCRIPT/build-status

if [ "$USE_STAGING" == "ON" ]
	then
		echo -- USING STAGING FOLDER: $STAGING_AREA_DEPS
		STAGING_AREA_DEPS=$STAGING_AREA/dependencies
		# Add staging libraries to runtime path
		export LD_LIBRARY_PATH=$STAGING_AREA_DEPS/lib:$QT/lib:$LD_LIBRARY_PATH

		CMAKE_OPTS=(\
			-DCMAKE_LIBRARY_PATH=$STAGING_AREA_DEPS \
			-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
			-DCMAKE_PREFIX_PATH=$QT\;$STAGING_AREA_DEPS \
			-DCMAKE_EXE_LINKER_FLAGS=-L$STAGING_AREA_DEPS\;-L$STAGING_AREA_DEPS/lib \ # Linker paths
			-DCMAKE_SHARED_LINKER_FLAGS=-L$STAGING_AREA_DEPS\;-L$STAGING_AREA_DEPS/lib \
			-DCMAKE_BUILD_TYPE=RelWithDebInfo \
			-DCMAKE_VERBOSE_MAKEFILE=ON \
		)
		echo  -- STAGING_DIR $STAGING_AREA_DEPS
	else
		echo -- NO STAGING: INSTALLING IN SYSTEM
		STAGING_AREA_DEPS=/usr/local
		export LD_LIBRARY_PATH=$QT/lib:$LD_LIBRARY_PATH:

		CMAKE_OPTS=(\
			-DCMAKE_PREFIX_PATH=$QT\;$STAGING_AREA_DEPS \
			-DCMAKE_BUILD_TYPE=RelWithDebInfo \
			-DCMAKE_VERBOSE_MAKEFILE=ON \
		)
fi

# libiio v0 and the dependencies built on it live in their own prefix (same layout as
# ci/ubuntu/ubuntu_build_process.sh, which builds the CI images). The v0 prefix is searched first so its
# libiio (iio.h, libiio.so.0) is picked over libiio v1; the RPATH keeps the installed v0 libraries off the
# libiio v1 compat libiio.so.0 in the default prefix.
if [ "$USE_STAGING" == "ON" ]; then
	LIBIIO_V0_PREFIX=$STAGING_AREA_DEPS/libiio-v0
else
	LIBIIO_V0_PREFIX=/opt/libiio-v0
fi
V0_CMAKE_OPTS="\
	-DCMAKE_INSTALL_PREFIX=$LIBIIO_V0_PREFIX \
	-DCMAKE_PREFIX_PATH=$LIBIIO_V0_PREFIX;$QT;$STAGING_AREA_DEPS \
	-DCMAKE_LIBRARY_PATH=$LIBIIO_V0_PREFIX/lib \
	-DCMAKE_INSTALL_RPATH=$LIBIIO_V0_PREFIX/lib \
	"

# Complete CMake command
CMAKE="$CMAKE_BIN ${CMAKE_OPTS[*]}"
echo -- USING CMAKE COMMAND:
echo $CMAKE
echo -- USING QT: $QT
echo -- USING QMAKE: $QMAKE_BIN

clone() {
	echo "#######CLONE#######"
	mkdir -p $STAGING_AREA
	pushd $STAGING_AREA
	[ -d 'libserialport' ] || git clone --recursive https://github.com/sigrokproject/libserialport -b $LIBSERIALPORT_BRANCH libserialport
	[ -d 'libiio' ]		|| git clone --recursive https://github.com/analogdevicesinc/libiio.git -b $LIBIIO_VERSION libiio
	[ -d 'libiio-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libiio.git -b $LIBIIO_V0_VERSION libiio-v0
	[ -d 'libad9361' ]	|| git clone --recursive https://github.com/analogdevicesinc/libad9361-iio.git -b $LIBAD9361_BRANCH libad9361
	[ -d 'libad9361-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libad9361-iio.git -b $LIBAD9361_V0_BRANCH libad9361-v0
	[ -d 'libm2k' ]		|| git clone --recursive https://github.com/analogdevicesinc/libm2k.git -b $LIBM2K_BRANCH libm2k
	[ -d 'libm2k-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libm2k.git -b $LIBM2K_V0_BRANCH libm2k-v0
	[ -d 'spdlog' ]		|| git clone --recursive https://github.com/gabime/spdlog.git -b $SPDLOG_BRANCH spdlog
	[ -d 'gr-scopy' ]	|| git clone --recursive https://github.com/analogdevicesinc/gr-scopy.git -b $GRSCOPY_BRANCH gr-scopy
	[ -d 'gr-m2k' ]		|| git clone --recursive https://github.com/analogdevicesinc/gr-m2k.git -b $GRM2K_BRANCH gr-m2k
	[ -d 'volk' ]		|| git clone --recursive https://github.com/gnuradio/volk.git -b $VOLK_BRANCH volk
	[ -d 'gnuradio' ]	|| git clone --recursive https://github.com/analogdevicesinc/gnuradio.git -b $GNURADIO_BRANCH gnuradio
	[ -d 'qwt' ]		|| git clone --recursive https://github.com/cseci/qwt.git -b $QWT_BRANCH qwt
	[ -d 'libsigrokdecode' ] || git clone --recursive https://github.com/sigrokproject/libsigrokdecode.git -b $LIBSIGROKDECODE_BRANCH libsigrokdecode
	[ -d 'libsigrok' ] || git clone --recursive https://github.com/sigrokproject/libsigrok.git -b $LIBSIGROK_BRANCH libsigrok
	[ -d 'sigrok-cli' ] || git clone --recursive https://github.com/sigrokproject/sigrok-cli.git -b $SIGROKCLI_BRANCH sigrok-cli
	[ -d 'libtinyiiod' ]	|| git clone --recursive https://github.com/analogdevicesinc/libtinyiiod.git -b $LIBTINYIIOD_BRANCH libtinyiiod
	[ -d 'KDDockWidgets' ] || git clone --recursive https://github.com/KDAB/KDDockWidgets.git -b $KDDOCK_BRANCH KDDockWidgets
	[ -d 'extra-cmake-modules' ] || git clone --recursive https://github.com/KDE/extra-cmake-modules.git -b $ECM_BRANCH extra-cmake-modules
	[ -d 'karchive' ] || git clone --recursive https://github.com/KDE/karchive.git -b $KARCHIVE_BRANCH karchive
	[ -d 'genalyzer' ] || git clone --recursive https://github.com/analogdevicesinc/genalyzer.git -b $GENALYZER_BRANCH genalyzer
	[ -d 'qcoro' ] || git clone --recursive https://github.com/qcoro/qcoro.git -b $QCORO_BRANCH qcoro
	popd
}

# Installing Qt using the aqt tool https://github.com/miurahr/aqtinstall
install_qt() {
	[ "$PYTHON_VERSION" == "python3.12" ] && sudo pip3 install --no-cache-dir --break-system-packages aqtinstall==$AQT_VERSION
	[ "$PYTHON_VERSION" == "python3.11" ] && sudo pip3 install --no-cache-dir aqtinstall==$AQT_VERSION
	# No extra modules: aqtinstall can't install qt3d for this Qt yet, so the IMU plugin (its only user) is disabled.
	sudo python3 -m aqt install-qt --outputdir $QT_INSTALL_LOCATION linux desktop $QT_VERSION linux_gcc_64
}

download_tools() {
	mkdir -p ${STAGING_AREA}
	pushd ${STAGING_AREA}

	if [ ! -d cmake ];then
		wget https://github.com/Kitware/CMake/releases/download/v3.29.0-rc2/cmake-3.29.0-rc2-linux-x86_64.tar.gz
		tar -xf cmake*.tar.gz && rm cmake*.tar.gz && mv cmake* cmake
	fi

	# linuxdeploy: tool for creating AppDirs
	if [ ! -f linuxdeploy-x86_64.AppImage ];then
		wget https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20240109-1/linuxdeploy-x86_64.AppImage
		chmod +x linuxdeploy-x86_64.AppImage
	fi

	# Handles Qt-specific deployment
	if [ ! -f linuxdeploy-plugin-qt-x86_64.AppImage ];then
		wget https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20240109-1/linuxdeploy-plugin-qt-x86_64.AppImage
		chmod +x linuxdeploy-plugin-qt-x86_64.AppImage
	fi

	# Creates the AppImage from AppDir
	if [ ! -f linuxdeploy-plugin-appimage-x86_64.AppImage ];then
		wget https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/1-alpha-20230713-1/linuxdeploy-plugin-appimage-x86_64.AppImage
		chmod +x linuxdeploy-plugin-appimage-x86_64.AppImage
	fi

	popd
}

build_with_cmake() {
	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON
	BUILD_FOLDER=$PWD/build
	rm -rf $BUILD_FOLDER
	mkdir -p $BUILD_FOLDER
	cd $BUILD_FOLDER
	$CMAKE $CURRENT_BUILD_CMAKE_OPTS ../
	make $JOBS
	if [ "$INSTALL" == "ON" ];then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi
	CURRENT_BUILD_CMAKE_OPTS=""
	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE
}

# Same as build_with_cmake, but builds against and installs into LIBIIO_V0_PREFIX.
build_with_cmake_v0() {
	CURRENT_BUILD_CMAKE_OPTS="$CURRENT_BUILD_CMAKE_OPTS $V0_CMAKE_OPTS"
	CPATH=$LIBIIO_V0_PREFIX/include${CPATH:+:$CPATH} \
	PKG_CONFIG_PATH=$LIBIIO_V0_PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH} \
		build_with_cmake $1
}

install_packages() {
	sudo DEBIAN_FRONTEND=noninteractive apt-get -y install

	sudo apt-get update
	sudo apt-get -y upgrade
	sudo apt-get -y --no-install-recommends install \
		$PYTHON_VERSION-full python3-pip lib$PYTHON_VERSION-dev libpython3-dev python3-numpy python3-packaging python3-mako \
		keyboard-configuration vim git wget unzip\
		g++ build-essential cmake curl autogen autoconf autoconf-archive pkg-config flex bison swig \
		subversion mesa-common-dev graphviz xserver-xorg gettext texinfo mm-common doxygen \
		libboost-all-dev libfftw3-dev liblog4cpp5v5 liblog4cpp5-dev \
		libxcb-xinerama0  libgmp3-dev libzip-dev libglib2.0-dev libglibmm-2.4-dev libsigc++-2.0-dev \
		libclang1 libmatio-dev liborc-0.4-dev libgl1-mesa-dev libavahi-client* libavahi-common* \
		libusb-1.0 libusb-1.0-0 libusb-1.0-0-dev libsndfile1-dev \
		libxkbcommon-x11-0 libncurses-dev libtool libaio-dev libzmq3-dev libxml2-dev
}

build_libserialport(){
	CURRENT_BUILD=libserialport
	pushd $STAGING_AREA/$CURRENT_BUILD
	git clean -xdf

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	./autogen.sh
	[ "$USE_STAGING" == "ON" ] && ./configure --prefix $STAGING_AREA_DEPS || ./configure
	make $JOBS
	if [ "$INSTALL" == "ON" ];then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi

	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE
	popd
}

build_libiio() {
	echo "### Building libiio - version $LIBIIO_VERSION"
	pushd $STAGING_AREA/libiio
	CURRENT_BUILD_CMAKE_OPTS="\
		-DWITH_TESTS:BOOL=OFF \
		-DWITH_MAN:BOOL=OFF \
		-DHAVE_DNS_SD:BOOL=ON \
		-DCSHARP_BINDINGS:BOOL=OFF \
		-DPYTHON_BINDINGS:BOOL=OFF \
		-DWITH_SERIAL_BACKEND:BOOL=ON \
		-DENABLE_IPV6:BOOL=OFF \
		-DINSTALL_UDEV_RULE:BOOL=OFF \
		-DWITH_IIOD_EMU:BOOL=ON \
		-DWITH_EMU_BACKEND:BOOL=ON \
		-DLIBIIO_COMPAT:BOOL=ON \
		"
	build_with_cmake $1
	popd
}

build_libiio_v0() {
	echo "### Building libiio - version $LIBIIO_V0_VERSION (prefix $LIBIIO_V0_PREFIX)"
	pushd $STAGING_AREA/libiio-v0
	CURRENT_BUILD_CMAKE_OPTS="\
		-DWITH_TESTS:BOOL=OFF \
		-DWITH_DOC:BOOL=OFF \
		-DHAVE_DNS_SD:BOOL=ON\
		-DWITH_MATLAB_BINDINGS:BOOL=OFF \
		-DCSHARP_BINDINGS:BOOL=OFF \
		-DPYTHON_BINDINGS:BOOL=OFF \
		-DWITH_SERIAL_BACKEND:BOOL=ON \
		-DENABLE_IPV6:BOOL=OFF \
		-DINSTALL_UDEV_RULE:BOOL=OFF
		"
	build_with_cmake_v0 $1
	popd
}

build_libad9361() {
	echo "### Building libad9361 - branch $LIBAD9361_BRANCH"
	pushd $STAGING_AREA/libad9361
	build_with_cmake $1
	popd
}

build_libad9361_v0() {
	echo "### Building libad9361 - branch $LIBAD9361_V0_BRANCH (prefix $LIBIIO_V0_PREFIX)"
	pushd $STAGING_AREA/libad9361-v0
	build_with_cmake_v0 $1
	popd
}

build_spdlog() {
	echo "### Building spdlog - branch $SPDLOG_BRANCH"
	pushd $STAGING_AREA/spdlog
	CURRENT_BUILD_CMAKE_OPTS="-DSPDLOG_BUILD_SHARED=ON"
	build_with_cmake $1
	popd
}

build_libm2k() {
	echo "### Building libm2k - branch $LIBM2K_BRANCH"
	pushd $STAGING_AREA/libm2k
	CURRENT_BUILD_CMAKE_OPTS="\
		-DENABLE_PYTHON=OFF \
		-DENABLE_CSHARP=OFF \
		-DBUILD_EXAMPLES=OFF \
		-DENABLE_TOOLS=OFF \
		-DINSTALL_UDEV_RULES=OFF \
		"
	build_with_cmake $1
	popd
}

build_libm2k_v0() {
	echo "### Building libm2k - branch $LIBM2K_V0_BRANCH (prefix $LIBIIO_V0_PREFIX)"
	pushd $STAGING_AREA/libm2k-v0
	CURRENT_BUILD_CMAKE_OPTS="\
		-DENABLE_PYTHON=OFF \
		-DENABLE_CSHARP=OFF \
		-DBUILD_EXAMPLES=OFF \
		-DENABLE_TOOLS=OFF \
		-DINSTALL_UDEV_RULES=OFF \
		"
	build_with_cmake_v0 $1
	popd
}

build_volk() {
	echo "### Building volk - branch $VOLK_BRANCH"
	pushd $STAGING_AREA/volk
	CURRENT_BUILD_CMAKE_OPTS="-DPYTHON_EXECUTABLE=/usr/bin/python3"
	build_with_cmake $1
	popd
}

build_gnuradio() {
	echo "### Building gnuradio - branch $GNURADIO_BRANCH"
	pushd $STAGING_AREA/gnuradio
	CURRENT_BUILD_CMAKE_OPTS="\
		-DPYTHON_EXECUTABLE=/usr/bin/python3 \
		-DENABLE_DEFAULT=OFF \
		-DENABLE_GNURADIO_RUNTIME=ON \
		-DENABLE_GR_ANALOG=ON \
		-DENABLE_GR_BLOCKS=ON \
		-DENABLE_GR_FFT=ON \
		-DENABLE_GR_FILTER=ON \
		-DENABLE_GR_IIO=ON \
		-DENABLE_POSTINSTALL=OFF
		"
	build_with_cmake_v0 $1
	popd
}

build_grscopy() {
	echo "### Building gr-scopy - branch $GRSCOPY_BRANCH"
	pushd $STAGING_AREA/gr-scopy
	build_with_cmake_v0 $1
	popd
}

build_grm2k() {
	echo "### Building gr-m2k - branch $GRM2K_BRANCH"
	pushd $STAGING_AREA/gr-m2k
	CURRENT_BUILD_CMAKE_OPTS="\
		-DENABLE_PYTHON=OFF \
		-DDIGITAL=OFF
		"
	build_with_cmake_v0 $1
	popd
}

build_qwt() {
	echo "### Building qwt - branch $QWT_BRANCH"
	pushd $STAGING_AREA/qwt
	git clean -xdf
	sed -i 's|/usr/local/qwt-$$QWT_VERSION-ma|/usr/local|g' qwtconfig.pri
	# Rename the produced library base name to qwt_scopy (and its SONAME in lockstep)
	sed -i 's|qwtLibraryTarget(qwt)|qwtLibraryTarget(qwt_scopy)|' src/src.pro
	sed -i 's|QWT_SONAME=libqwt.so|QWT_SONAME=libqwt_scopy.so|' src/src.pro
	# The designer/examples/playground/tests subprojects link the library by its
	# old name (qwtAddLibrary(..., qwt)); update those to match the rename above,
	# otherwise they fail with `ld: cannot find -lqwt`. (Gap in PR #2291.)
	sed -i 's|qwtAddLibrary($${QWT_OUT_ROOT}/lib, qwt)|qwtAddLibrary($${QWT_OUT_ROOT}/lib, qwt_scopy)|' \
		designer/designer.pro examples/examples.pri playground/playground.pri tests/tests.pri

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	if [ "$USE_STAGING" == "ON" ]
	then
		$QMAKE_BIN INCLUDEPATH=$STAGING_AREA_DEPS/include LIBS=-L$STAGING_AREA_DEPS/lib qwt.pro
		make $JOBS
		if [ "$INSTALL" == "ON" ];then
			make INSTALL_ROOT=$STAGING_AREA_DEPS install
		fi
		cp -r $STAGING_AREA_DEPS/usr/local/* $STAGING_AREA_DEPS/
	else
		$QMAKE_BIN qwt.pro
		make $JOBS
		if [ "$INSTALL" == "ON" ];then
			sudo make install
		fi
	fi

	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE

	popd
}

build_libsigrokdecode() {
	echo "### Building libsigrokdecode - branch $LIBSIGROKDECODE_BRANCH"
	pushd $STAGING_AREA/libsigrokdecode
	git clean -xdf
	./autogen.sh

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	if [ "$USE_STAGING" == "ON" ]
	then
		./configure --prefix $STAGING_AREA_DEPS
		LD_RUN_PATH=$STAGING_AREA_DEPS/lib make $JOBS
	else
		./configure
		make $JOBS
	fi

	if [ "$INSTALL" == "ON" ];then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi

	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE

	popd
}

build_libsigrok() {
	echo "### Building libsigrok - branch $LIBSIGROK_BRANCH"
	pushd $STAGING_AREA/libsigrok
	git clean -xdf
	./autogen.sh

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	if [ "$USE_STAGING" == "ON" ]
	then
		./configure --prefix $STAGING_AREA_DEPS --disable-all-drivers --disable-bindings
		LD_RUN_PATH=$STAGING_AREA_DEPS/lib make $JOBS
	else
		./configure --disable-all-drivers --disable-bindings
		make $JOBS
	fi

	if [ "$INSTALL" == "ON" ];then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi

	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE

	popd
}

build_sigrok-cli() {
	echo "### Building sigrok-cli - branch $SIGROKCLI_BRANCH"
	pushd $STAGING_AREA/sigrok-cli
	git clean -xdf
	./autogen.sh

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	if [ "$USE_STAGING" == "ON" ]
	then
		PKG_CONFIG_PATH=$STAGING_AREA_DEPS/lib/pkgconfig ./configure --prefix $STAGING_AREA_DEPS
		LD_RUN_PATH=$STAGING_AREA_DEPS/lib make $JOBS
	else
		./configure
		make $JOBS
	fi

	if [ "$INSTALL" == "ON" ];then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi

	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" \
	>> $BUILD_STATUS_FILE

	popd
}

build_libtinyiiod() {
	echo "### Building libtinyiiod - branch $LIBTINYIIOD_BRANCH"
	pushd $STAGING_AREA/libtinyiiod
	CURRENT_BUILD_CMAKE_OPTS="-DBUILD_EXAMPLES=OFF"
	build_with_cmake_v0 $1
	popd
}

# libiio v0 emulator (libtinyiiod based). libiio v1 builds ship iiod-emu, built with libiio itself.
build_iio-emu() {
	echo "### Building iio-emu - branch $IIOEMU_BRANCH"
	mkdir -p $STAGING_AREA
	pushd $STAGING_AREA
	[ -d 'iio-emu' ] || git clone --recursive https://github.com/analogdevicesinc/iio-emu -b $IIOEMU_BRANCH iio-emu
	pushd $STAGING_AREA/iio-emu
	build_with_cmake_v0 OFF
	popd
	popd
}

build_kddock () {
	echo "### Building KDDockWidgets - version $KDDOCK_BRANCH"
	pushd $STAGING_AREA/KDDockWidgets
	# FRONTENDS=qtwidgets drops the Qt Quick/QML backend (Scopy is 100% QtWidgets).
	CURRENT_BUILD_CMAKE_OPTS="-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS -DKDDockWidgets_QT6=ON -DKDDockWidgets_FRONTENDS=qtwidgets"
	build_with_cmake $1
	popd
}

build_ecm() {
	echo "### Building extra-cmake-modules (ECM) - branch $ECM_BRANCH"
	pushd $STAGING_AREA/extra-cmake-modules
	CURRENT_BUILD_CMAKE_OPTS="-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS -DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF"
	build_with_cmake $1
	popd
}

build_karchive () {
	echo "### Building karchive - version $KARCHIVE_BRANCH"
	export CMAKE_PREFIX_PATH=$STAGING_AREA_DEPS/share/ECM/cmake:$CMAKE_PREFIX_PATH
	pushd $STAGING_AREA/karchive
	CURRENT_BUILD_CMAKE_OPTS="-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS -DBUILD_TESTING=OFF -DWITH_OPENSSL=OFF"
	build_with_cmake $1
	popd
}

build_genalyzer() {
	echo "### Building genalyzer - branch $GENALYZER_BRANCH"
	pushd $STAGING_AREA/genalyzer
	CURRENT_BUILD_CMAKE_OPTS="\
		-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
		-DBUILD_TESTING=OFF \
		-DBUILD_SHARED_LIBS=ON \
		"
	build_with_cmake $1
	popd
}

build_qcoro() {
	echo "### Building qcoro - version $QCORO_BRANCH"
	pushd $STAGING_AREA/qcoro
	CURRENT_BUILD_CMAKE_OPTS="\
		-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
		-DQCORO_BUILD_EXAMPLES=OFF \
		-DQCORO_BUILD_TESTING=OFF \
		-DBUILD_TESTING=OFF \
		-DQCORO_WITH_QTWEBSOCKETS=OFF \
		-DQCORO_WITH_QTQUICK=OFF \
		-DQCORO_WITH_QML=OFF \
		-DBUILD_SHARED_LIBS=ON \
		"
	build_with_cmake $1
	popd
}

build_scopy() {
	echo "### Building scopy - libiio v$SCOPY_LIBIIO_VERSION"
	pushd $SRC_DIR
	[ -f /home/runner/build-status ] && cp /home/runner/build-status $SRC_DIR/build-status
	[ $CI_SCRIPT ] && git config --global --add safe.directory $SRC_DIR
	# Match the CI dependency image: adc is the only gnuradio consumer, and
	# sigrok/python are the libsigrokdecode core path. Without these the build fails at configure
	# in the CI images (gr-util -> find_package(Gnuradio REQUIRED), pkg_check_modules(libsigrokdecode
	# REQUIRED)). Keep in step with build_scopy in ci/ubuntu/ubuntu_build_process.sh.
	CURRENT_BUILD_CMAKE_OPTS="\
		-DPYTHON_EXECUTABLE=/usr/bin/$PYTHON_VERSION \
		-DCMAKE_INSTALL_PREFIX=$APP_DIR/usr \
		-DENABLE_ALL_PACKAGES=ON \
		-DENABLE_PACKAGE_M2K=OFF
		-DENABLE_PLUGIN_ADC=OFF
		-DWITH_SIGROK=OFF
		-DWITH_PYTHON=OFF
		-DSCOPY_LIBIIO_VERSION=$SCOPY_LIBIIO_VERSION
		"
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		CURRENT_BUILD_CMAKE_OPTS="$CURRENT_BUILD_CMAKE_OPTS \
			-DIIO_INCLUDE_DIRS=$LIBIIO_V0_PREFIX/include \
			-DIIO_LIBRARIES=$LIBIIO_V0_PREFIX/lib/libiio.so \
			-DCMAKE_PREFIX_PATH=$LIBIIO_V0_PREFIX;$QT;$STAGING_AREA_DEPS \
			"
	fi
	build_with_cmake OFF
	popd
}

# Assembles all files needed for the AppImage following the AppDir specification
# https://docs.appimage.org/reference/appdir.html
create_appdir(){

	rm -rf $APP_DIR

	pushd ${SRC_DIR}/build
	make install
	popd

	pushd ${STAGING_AREA}
	EMU_BUILD_FOLDER=$STAGING_AREA/iio-emu/build
	LIBS=$(find $APP_DIR/usr -type f -name "libscopy*.so")
	COPY_DEPS=${SRC_DIR}/ci/x86_64/copy-deps.sh

	export QMAKE=$QMAKE_BIN  # AppImage Qt plugin needs to find qmake

	# Workaround for running AppImages in Docker
	# AppImages require FUSE which isn't available in Docker
	# This flag makes them extract and run instead
	export PATH=$QT:$PATH
	LD_LIBRARY_PATH=$LD_LIBRARY_PATH:$STAGING_AREA_DEPS/lib:$QT/lib:$APP_DIR/usr/lib
	# libiio v0: resolve libiio.so.0 (and libad9361) from the v0 prefix, not the libiio v1 compat library.
	[ "$SCOPY_LIBIIO_VERSION" == "0" ] && LD_LIBRARY_PATH=$LIBIIO_V0_PREFIX/lib:$LD_LIBRARY_PATH
	sudo ldconfig
	export APPIMAGE_EXTRACT_AND_RUN=1

	# Run linuxdeploy to create basic AppDir structure
	${STAGING_AREA}/linuxdeploy-x86_64.AppImage \
		--appdir  $APP_DIR \
		--executable $APP_DIR/usr/bin/scopy \
		--custom-apprun $SRC_DIR/ci/general/AppRun \
		--desktop-file $SRC_DIR/ci/general/scopy.desktop \
		--icon-file $SRC_DIR/gui/res/scopy.png \
		--plugin qt

	$COPY_DEPS "$LIBS" $APP_DIR/usr/lib

	# Emulator: iiod-emu (from libiio v1) or iio-emu + libtinyiiod (libiio v0)
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		cp $EMU_BUILD_FOLDER/iio-emu $APP_DIR/usr/bin
		cp $LIBIIO_V0_PREFIX/lib/tinyiiod.so* $APP_DIR/usr/lib
		$COPY_DEPS $APP_DIR/usr/bin/iio-emu $APP_DIR/usr/lib
	else
		cp $STAGING_AREA_DEPS/bin/iiod-emu $APP_DIR/usr/bin
		$COPY_DEPS $APP_DIR/usr/bin/iiod-emu $APP_DIR/usr/lib
	fi

	cp $STAGING_AREA_DEPS/bin/sigrok-cli $APP_DIR/usr/bin
	$COPY_DEPS $APP_DIR/usr/bin/sigrok-cli $APP_DIR/usr/lib

	# Copy Python runtime. With WITH_PYTHON=OFF, PYTHON_VERSION is never written to the cache
	# (core/CMakeLists.txt sets it inside the if(WITH_PYTHON) block), so the grep comes back empty.
	# Guard it: an empty version would make python_path "/usr/lib/" and copy all of /usr/lib.
	# The trailing `|| true` is required: this script runs under `set -e`, and the final `grep -o`
	# exits 1 when it matches nothing, which the assignment inherits and which would abort the
	# whole script here - before the check below could run.
	FOUND_PYTHON_VERSION=$(grep 'PYTHON_VERSION' $SRC_DIR/build/CMakeCache.txt | awk -F= '{print $2}' | grep -o 'python[0-9]\+\.[0-9]\+' || true)
	[ -z "$FOUND_PYTHON_VERSION" ] && FOUND_PYTHON_VERSION=$(ldd $APP_DIR/usr/bin/sigrok-cli | grep -o 'libpython3\.[0-9]\+' | head -1 | sed 's/^lib//' || true)
	if [ -n "$FOUND_PYTHON_VERSION" ] && [ -d /usr/lib/$FOUND_PYTHON_VERSION ]; then
		python_path=/usr/lib/$FOUND_PYTHON_VERSION
		cp -r $python_path $APP_DIR/usr/lib
	else
		echo "Python runtime not bundled (built with WITH_PYTHON=OFF)"
	fi

	# Copy protocol decoders. Absent when built with WITH_SIGROK=OFF, which is the case in the CI
	# dependency images - not an error there, so warn instead of failing the packaging step.
	if [ -d $STAGING_AREA_DEPS/share/libsigrokdecode/decoders ]; then
		cp -r $STAGING_AREA_DEPS/share/libsigrokdecode/decoders $APP_DIR/usr/lib
	elif [ -d $STAGING_AREA/libsigrokdecode/decoders ];then
		cp -r $STAGING_AREA/libsigrokdecode/decoders $APP_DIR/usr/lib
	else
		echo  "No decoders for libsigrokdecode found (built with WITH_SIGROK=OFF)"
	fi

	# spdlog is a gnuradio transitive dep, absent from the CI images (gr-util is not built).
	if ls $STAGING_AREA_DEPS/lib/libspdlog.so* >/dev/null 2>&1; then
		cp $STAGING_AREA_DEPS/lib/libspdlog.so* $APP_DIR/usr/lib
	else
		echo "libspdlog not bundled (gnuradio stack not present)"
	fi
	cp -r $QT/plugins $APP_DIR/usr

	cp $QT/lib/libQt6XcbQpa.so* $APP_DIR/usr/lib
	cp $QT/lib/libQt6WaylandClient.so* $APP_DIR/usr/lib
	cp $QT/lib/libQt6EglFSDeviceIntegration.so* $APP_DIR/usr/lib
	cp $QT/lib/libQt6DBus.so* $APP_DIR/usr/lib

	cp $STAGING_AREA_DEPS/lib/libgenalyzer.so* $APP_DIR/usr/lib

	cp /usr/lib/x86_64-linux-gnu/libXdmcp.so* $APP_DIR/usr/lib
	cp /usr/lib/x86_64-linux-gnu/libbsd.so* $APP_DIR/usr/lib
	cp /usr/lib/x86_64-linux-gnu/libXau.so* $APP_DIR/usr/lib
	cp /usr/lib/x86_64-linux-gnu/libffi.so* $APP_DIR/usr/lib
	popd
}

# Packages the AppDir into a single executable file
create_appimage(){
	rm -rf $APP_IMAGE

	pushd ${STAGING_AREA}
	export APPIMAGE_EXTRACT_AND_RUN=1
	${STAGING_AREA}/linuxdeploy-plugin-appimage-x86_64.AppImage --appdir $APP_DIR
	mv Scopy*.AppImage $APP_IMAGE
	chmod +x $APP_IMAGE
	popd
}

generate_ci_envs(){
	$SRC_DIR/ci/general/gen_ci_envs.sh > $SRC_DIR/ci/x86_64/gh-actions.envs
}

move_tools(){
	[ -d /home/runner/staging ] && mv /home/runner/staging $STAGING_AREA || echo "Staging folder not found or already moved"
	if [ ! -d $STAGING_AREA ]; then
		echo "Missing tools folder, downloading now"
		download_tools
	fi
}

move_appimage(){
	mv $APP_IMAGE $SRC_DIR
}


# Helper Functions

# Build all dependencies from source
build_deps(){
	clone
	download_tools
	build_libserialport ON
	build_libiio ON
	build_libad9361 ON
	build_libm2k ON
	build_spdlog ON
	build_volk ON
	build_qwt ON
	build_libsigrokdecode ON
	build_libsigrok ON
	build_sigrok-cli ON
	build_kddock ON
	build_ecm ON
	build_karchive ON
	build_genalyzer ON
	build_qcoro ON
	# libiio v0 and its consumers, installed into LIBIIO_V0_PREFIX
	build_libiio_v0 ON
	build_libad9361_v0 ON
	build_libm2k_v0 ON
	build_gnuradio ON
	build_grscopy ON
	build_grm2k ON
	build_libtinyiiod ON
}

# Complete build from source to AppImage
run_workflow(){
	[ "$CI_SCRIPT" == "ON" ] && move_tools || download_tools
	[ "$SCOPY_LIBIIO_VERSION" == "0" ] && build_iio-emu	# libiio v0 emulator (v1 ships iiod-emu)
	build_scopy         # Build application
	create_appdir       # Assemble files
	create_appimage     # Package AppImage
	move_appimage       # Move to output location
}

# Download build tools only
get_tools(){
	install_packages
	download_tools
}

# Build AppImage assuming dependencies exist
generate_appimage(){
	download_tools
	[ "$SCOPY_LIBIIO_VERSION" == "0" ] && build_iio-emu
	build_scopy
	create_appdir
	create_appimage
}

# Complete system setup including Qt
configure_system(){
	install_packages    # System packages
	install_qt          # Qt framework
	build_deps          # All dependencies
	download_tools      # Build tools
}

for arg in $@; do
	$arg
done
