#!/bin/bash -xe

# Qt6 Build and Install Dependencies for Ubuntu
# ===========================
# Usage: ./ubuntu_build_process.sh configure_system

## Set STAGING
USE_STAGING=OFF
##

SRC_DIR=$(git rev-parse --show-toplevel 2>/dev/null ) || \
SRC_DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && cd ../../ && pwd )

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

# Shared Qt and Qt-dependent library versions. docker build has no repo, so create_docker_image.sh
# copies versions.sh next to this script.
if [ -f "$SRC_DIR/ci/versions.sh" ]; then
	source "$SRC_DIR/ci/versions.sh"
else
	source "$SRC_SCRIPT/versions.sh"
fi

[ "$CI_SCRIPT" == "ON" ] && USE_STAGING=OFF

LIBSERIALPORT_BRANCH=master
LIBIIO_VERSION=v1.0.0
LIBIIO_V0_VERSION=v0.26
LIBAD9361_BRANCH=main
LIBAD9361_V0_BRANCH=libad9361-iio-v0
LIBAD9166_BRANCH=libad9166-iio-v0
LIBM2K_BRANCH=libiio-v1
LIBM2K_V0_BRANCH=main
QWT_BRANCH=qwt-multiaxes-updated
LIBTINYIIOD_BRANCH=master
IIOEMU_BRANCH=main
GENALYZER_BRANCH=main
LIBSIGROKDECODE_BRANCH=master
LIBSIGROK_BRANCH=master
SIGROKCLI_BRANCH=master

STAGING_AREA=$SRC_SCRIPT/staging_ubuntu
QT_INSTALL_LOCATION=/opt/Qt
QT=$QT_INSTALL_LOCATION/$QT_VERSION/gcc_64
QMAKE_BIN=$QT/bin/qmake6
JOBS=-j14
STAGING_AREA=$SRC_SCRIPT/staging_ubuntu

# default python version used in CI scripts, can be changed to match locally installed python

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
                LIBCLANG_PKG=libclang1-21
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

CMAKE_DOWNLOAD_LINK=https://github.com/Kitware/CMake/releases/download/v3.29.0-rc2/cmake-3.29.0-rc2-linux-x86_64.tar.gz
CMAKE_BIN=$STAGING_AREA/cmake/bin/cmake

if [ "$USE_STAGING" == "ON" ]
	then
		echo -- USING STAGING FOLDER: $STAGING_AREA_DEPS
		STAGING_AREA_DEPS=$STAGING_AREA/dependencies
		export LD_LIBRARY_PATH=$STAGING_AREA_DEPS/lib:$QT/lib:$LD_LIBRARY_PATH
		CMAKE_OPTS=(\
			-DCMAKE_LIBRARY_PATH=$STAGING_AREA_DEPS \
			-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
			-DCMAKE_PREFIX_PATH=$QT\;$STAGING_AREA_DEPS \
			-DCMAKE_EXE_LINKER_FLAGS=-L$STAGING_AREA_DEPS\;-L$STAGING_AREA_DEPS/lib \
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
			-DCMAKE_PREFIX_PATH=$QT \
			-DCMAKE_BUILD_TYPE=RelWithDebInfo \
			-DCMAKE_VERBOSE_MAKEFILE=ON \
			-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
		)
fi

# libiio v0 and the dependencies built on it live in their own prefix, so one image serves both
# Scopy builds: SCOPY_LIBIIO_VERSION=1 (default, libiio v1 from the default prefix) and
# SCOPY_LIBIIO_VERSION=0 (libiio v0 from LIBIIO_V0_PREFIX).
SCOPY_LIBIIO_VERSION=${SCOPY_LIBIIO_VERSION:-1}
if [ "$USE_STAGING" == "ON" ]; then
	LIBIIO_V0_PREFIX=$STAGING_AREA_DEPS/libiio-v0
else
	LIBIIO_V0_PREFIX=/opt/libiio-v0
fi
# The v0 prefix is searched first so its libiio (iio.h, libiio.so.0) is picked over libiio v1. The RPATH keeps the
# installed v0 libraries off the libiio v1 compat libiio.so.0 in the default prefix.
V0_CMAKE_OPTS="\
	-DCMAKE_INSTALL_PREFIX=$LIBIIO_V0_PREFIX \
	-DCMAKE_PREFIX_PATH=$LIBIIO_V0_PREFIX;$QT;$STAGING_AREA_DEPS \
	-DCMAKE_LIBRARY_PATH=$LIBIIO_V0_PREFIX/lib \
	-DCMAKE_INSTALL_RPATH=$LIBIIO_V0_PREFIX/lib \
	"

CMAKE="$CMAKE_BIN ${CMAKE_OPTS[*]}"
echo -- USING CMAKE COMMAND:
echo $CMAKE
echo -- USING QT: $QT
echo -- USING QMAKE: $QMAKE_BIN

download_cmake() {
	echo "#######DOWNLOAD CMAKE#######"
	mkdir -p ${STAGING_AREA}
	pushd ${STAGING_AREA}
	if [ ! -d cmake ];then
		wget ${CMAKE_DOWNLOAD_LINK}
		# unzip and rename
		tar -xf cmake*.tar.gz && rm cmake*.tar.gz && mv cmake* cmake
	else
		echo "Cmake already downloaded"
	fi
	popd
}

clone() {
	echo "#######CLONE#######"
	mkdir -p $STAGING_AREA
	pushd $STAGING_AREA
	[ -d 'libserialport' ] || git clone --recursive https://github.com/sigrokproject/libserialport -b $LIBSERIALPORT_BRANCH libserialport
	[ -d 'libiio' ]		|| git clone --recursive https://github.com/analogdevicesinc/libiio.git -b $LIBIIO_VERSION libiio
	[ -d 'libiio-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libiio.git -b $LIBIIO_V0_VERSION libiio-v0
	[ -d 'libad9361' ]	|| git clone --recursive https://github.com/analogdevicesinc/libad9361-iio.git -b $LIBAD9361_BRANCH libad9361
	[ -d 'libad9361-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libad9361-iio.git -b $LIBAD9361_V0_BRANCH libad9361-v0
	[ -d 'libad9166' ]	|| git clone --recursive https://github.com/analogdevicesinc/libad9166-iio.git -b $LIBAD9166_BRANCH libad9166
	[ -d 'libm2k' ]		|| git clone --recursive https://github.com/analogdevicesinc/libm2k.git -b $LIBM2K_BRANCH libm2k
	[ -d 'libm2k-v0' ]	|| git clone --recursive https://github.com/analogdevicesinc/libm2k.git -b $LIBM2K_V0_BRANCH libm2k-v0
	[ -d 'qwt' ]		|| git clone --recursive https://github.com/cseci/qwt.git -b $QWT_BRANCH qwt
	[ -d 'libtinyiiod' ]	|| git clone --recursive https://github.com/analogdevicesinc/libtinyiiod.git -b $LIBTINYIIOD_BRANCH libtinyiiod
	[ -d 'iio-emu' ]	|| git clone --recursive https://github.com/analogdevicesinc/iio-emu -b $IIOEMU_BRANCH iio-emu
	[ -d 'KDDockWidgets' ] || git clone --recursive https://github.com/KDAB/KDDockWidgets.git -b $KDDOCK_BRANCH KDDockWidgets
	[ -d 'extra-cmake-modules' ] || git clone --recursive https://github.com/KDE/extra-cmake-modules.git -b $ECM_BRANCH extra-cmake-modules
	[ -d 'karchive' ] || git clone --recursive https://github.com/KDE/karchive.git -b $KARCHIVE_BRANCH karchive
	[ -d 'genalyzer' ] || git clone --recursive https://github.com/analogdevicesinc/genalyzer.git -b $GENALYZER_BRANCH genalyzer
	[ -d 'qcoro' ] || git clone --recursive https://github.com/qcoro/qcoro.git -b $QCORO_BRANCH qcoro
	[ -d 'libsigrokdecode' ] || git clone --recursive https://github.com/sigrokproject/libsigrokdecode.git -b $LIBSIGROKDECODE_BRANCH libsigrokdecode
	[ -d 'libsigrok' ] || git clone --recursive https://github.com/sigrokproject/libsigrok.git -b $LIBSIGROK_BRANCH libsigrok
	[ -d 'sigrok-cli' ] || git clone --recursive https://github.com/sigrokproject/sigrok-cli.git -b $SIGROKCLI_BRANCH sigrok-cli
	popd
}

build_with_cmake() {
	download_cmake
	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON
	BUILD_FOLDER=$PWD/build
	rm -rf $BUILD_FOLDER
	mkdir -p $BUILD_FOLDER
	cd $BUILD_FOLDER
	$CMAKE $CURRENT_BUILD_CMAKE_OPTS ../
	make $JOBS
	if [ "$INSTALL" == "ON" ]; then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install; fi
	fi
	CURRENT_BUILD_CMAKE_OPTS=""
}

# Same as build_with_cmake, but builds against and installs into LIBIIO_V0_PREFIX.
build_with_cmake_v0() {
	CURRENT_BUILD_CMAKE_OPTS="$CURRENT_BUILD_CMAKE_OPTS $V0_CMAKE_OPTS"
	CPATH=$LIBIIO_V0_PREFIX/include${CPATH:+:$CPATH} \
	PKG_CONFIG_PATH=$LIBIIO_V0_PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH} \
		build_with_cmake $1
}

build_with_autotools() {
	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON
	git clean -xdf
	./autogen.sh
	if [ "$USE_STAGING" == "ON" ]; then
		PKG_CONFIG_PATH=$STAGING_AREA_DEPS/lib/pkgconfig ./configure --prefix $STAGING_AREA_DEPS $CURRENT_BUILD_CONFIGURE_OPTS
		LD_RUN_PATH=$STAGING_AREA_DEPS/lib make $JOBS
	else
		./configure $CURRENT_BUILD_CONFIGURE_OPTS
		make $JOBS
	fi
	if [ "$INSTALL" == "ON" ]; then
		if [ "$USE_STAGING" == "ON" ]; then make install; else sudo make install && sudo ldconfig; fi
	fi
	CURRENT_BUILD_CONFIGURE_OPTS=""
}

install_packages() {
	sudo apt update
	sudo apt -y upgrade
	sudo apt-get -y --no-install-recommends install \
		$PYTHON_VERSION-full python3-pip lib$PYTHON_VERSION-dev libpython3-dev python3-numpy python3-packaging python3-mako \
		keyboard-configuration vim git wget unzip\
		g++ build-essential cmake curl autogen autoconf autoconf-archive pkg-config \
		flex bison \
		subversion mesa-common-dev graphviz xserver-xorg gettext texinfo mm-common doxygen \
		libfftw3-dev \
		libxcb-xinerama0 libzip-dev libglib2.0-dev \
		${LIBCLANG_PKG:-libclang1} libgl1-mesa-dev libavahi-client* libavahi-common* \
		libusb-1.0 libusb-1.0-0 libusb-1.0-0-dev libsndfile1-dev \
		libxkbcommon-x11-0 libncurses-dev libtool libaio-dev libxml2-dev \
		libglu1-mesa-dev libxkbcommon-dev libvulkan-dev \
		libzstd-dev libbz2-dev liblzma-dev \
		libxcb-cursor0 libxcb-icccm4 libxcb-keysyms1 libxcb-shape0
}

install_qt() {
	# installing Qt6 using the aqt tool https://github.com/miurahr/aqtinstall
	[ "$PYTHON_VERSION" == "python3.14" ] && sudo pip3 install --no-cache-dir --break-system-packages aqtinstall==$AQT_VERSION
	[ "$PYTHON_VERSION" == "python3.12" ] && sudo pip3 install --no-cache-dir --break-system-packages aqtinstall==$AQT_VERSION
	[ "$PYTHON_VERSION" == "python3.11" ] && sudo pip3 install --no-cache-dir aqtinstall==$AQT_VERSION
	# No extra modules: aqtinstall can't install qt3d for this Qt yet, so the IMU plugin (its only user) is disabled.
	sudo python3 -m aqt install-qt --outputdir $QT_INSTALL_LOCATION linux desktop $QT_VERSION linux_gcc_64
}

build_libserialport(){
	CURRENT_BUILD=libserialport
	pushd $STAGING_AREA/$CURRENT_BUILD
	git clean -xdf

	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON

	./autogen.sh
	[ "$USE_STAGING" == "ON" ] && ./configure --prefix $STAGING_AREA_DEPS  || ./configure

	make $JOBS
	[ "$INSTALL" == "ON" ] && sudo make install
	popd
}

build_libsigrokdecode() {
	echo "### Building libsigrokdecode - branch $LIBSIGROKDECODE_BRANCH"
	pushd $STAGING_AREA/libsigrokdecode
	build_with_autotools $1
	popd
}

build_libsigrok() {
	echo "### Building libsigrok - branch $LIBSIGROK_BRANCH"
	pushd $STAGING_AREA/libsigrok
	CURRENT_BUILD_CONFIGURE_OPTS="--disable-all-drivers --disable-bindings"
	build_with_autotools $1
	popd
}

build_sigrok-cli() {
	echo "### Building sigrok-cli - branch $SIGROKCLI_BRANCH"
	pushd $STAGING_AREA/sigrok-cli
	build_with_autotools $1
	popd
}

build_libiio() {
	echo "### Building libiio - version $LIBIIO_VERSION"
	pushd $STAGING_AREA/libiio
	CURRENT_BUILD_CMAKE_OPTS="\
		-DWITH_TESTS:BOOL=OFF \
		-DWITH_MAN:BOOL=OFF \
		-DHAVE_DNS_SD:BOOL=OFF \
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
		-DHAVE_DNS_SD:BOOL=OFF\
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

build_libad9166() {
	echo "### Building libad9166 - branch $LIBAD9166_BRANCH"
	pushd $STAGING_AREA/libad9166
	build_with_cmake_v0 $1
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

	if [ "$USE_STAGING" == "ON" ]; then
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
	popd
}

build_libtinyiiod() {
	echo "### Building libtinyiiod - branch $LIBTINYIIOD_BRANCH"
	pushd $STAGING_AREA/libtinyiiod
	CURRENT_BUILD_CMAKE_OPTS="-DBUILD_EXAMPLES=OFF"
	build_with_cmake_v0 $1
	popd
}

build_kddock () {
	echo "### Building KDDockWidgets - version $KDDOCK_BRANCH"
	pushd $STAGING_AREA/KDDockWidgets
	# FRONTENDS=qtwidgets drops the Qt Quick/QML backend (Scopy is 100% QtWidgets).
	CURRENT_BUILD_CMAKE_OPTS="-DKDDockWidgets_QT6=ON -DKDDockWidgets_FRONTENDS=qtwidgets"
	build_with_cmake $1
	popd
}

build_ecm() {
	echo "### Building extra-cmake-modules (ECM) - branch $ECM_BRANCH"
	pushd $STAGING_AREA/extra-cmake-modules
	CURRENT_BUILD_CMAKE_OPTS="-DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF"
	build_with_cmake $1
	popd
}

build_karchive () {
	echo "### Building karchive - version $KARCHIVE_BRANCH"
	export CMAKE_PREFIX_PATH=$STAGING_AREA_DEPS/share/ECM/cmake:$CMAKE_PREFIX_PATH
	pushd $STAGING_AREA/karchive
	CURRENT_BUILD_CMAKE_OPTS="-DBUILD_TESTING=OFF -DWITH_OPENSSL=OFF"
	build_with_cmake $1
	popd
}

build_genalyzer() {
	echo "### Building genalyzer - branch $GENALYZER_BRANCH"
	pushd $STAGING_AREA/genalyzer
	CURRENT_BUILD_CMAKE_OPTS="\
		-DBUILD_TESTING=OFF \
		-DBUILD_SHARED_LIBS=ON \
		"
	build_with_cmake $1
	popd
}

build_iio-emu() {
	echo "### Building iio-emu - branch $IIOEMU_BRANCH"
	pushd $STAGING_AREA/iio-emu
	build_with_cmake_v0 $1
	popd
}

build_qcoro() {
	echo "### Building qcoro - version $QCORO_BRANCH"
	pushd $STAGING_AREA/qcoro
	CURRENT_BUILD_CMAKE_OPTS="\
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
	git config --global --add safe.directory $SRC_DIR
	ls -la $SRC_DIR
	pushd $SRC_DIR
	# Dependency-rework pass: disable the only gnuradio consumer (adc) and
	# the sigrok/python core path so the dropped deps are not required.
	CURRENT_BUILD_CMAKE_OPTS="\
		-DENABLE_ALL_PACKAGES=ON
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

#
# Helper functions
#

build_deps(){
	clone
	build_libserialport ON
	build_libsigrokdecode ON
	build_libsigrok ON
	build_sigrok-cli ON
	build_libiio ON
	build_libad9361 ON
	build_libm2k ON
	build_qwt ON
	build_kddock ON
	build_ecm ON
	build_karchive ON
	build_genalyzer ON
	build_qcoro ON
	# libiio v0 and its consumers, installed into LIBIIO_V0_PREFIX
	build_libiio_v0 ON
	build_libad9361_v0 ON
	build_libad9166 ON
	build_libm2k_v0 ON
	build_libtinyiiod ON
	build_iio-emu ON
}

configure_system(){
	install_packages
	install_qt
	build_deps
}

for arg in $@; do
	$arg
done
