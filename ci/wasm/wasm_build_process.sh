#!/bin/bash -xe

# Scopy for WebAssembly (Emscripten, Qt6 JSPI): build the dependencies and Scopy
# ===========================
# Usage: ./wasm_build_process.sh configure_system
#
# Everything is built with -fwasm-exceptions, because JSPI can't be combined with Emscripten's JS-based exceptions
# (-fexceptions); mixing both in one program doesn't link.

SRC_DIR=$(git rev-parse --show-toplevel 2>/dev/null ) || \
SRC_DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && cd ../../ && pwd )

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

WASM_DIR=$SRC_DIR/wasm

LIBUSB_BRANCH=v1.0.30
LIBXML2_BRANCH=v2.15.4
ZSTD_BRANCH=v1.5.7
LIBIIO_VERSION=v1.0.0
GENALYZER_BRANCH=main
QCORO_BRANCH=v0.13.0
QWT_BRANCH=qwt-multiaxes-updated
KDDOCK_BRANCH=2.2
ECM_BRANCH=v6.32.0
KARCHIVE_BRANCH=v6.32.0
FFTW_VERSION=3.3.11
FFTW_DOWNLOAD_LINK=https://www.fftw.org/fftw-$FFTW_VERSION.tar.gz

STAGING_AREA=${STAGING_AREA:-$SRC_SCRIPT/staging_wasm}
STAGING_AREA_DEPS=$STAGING_AREA/dependencies
EMSDK_VERSION=5.0.5
EMSDK_ROOT=$STAGING_AREA/emsdk
EMSDK_CMAKE=$EMSDK_ROOT/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake

QT_VERSION=6.12.1
QT_INSTALL_LOCATION=$STAGING_AREA/Qt
QT_HOST=$QT_INSTALL_LOCATION/$QT_VERSION/gcc_64
QT=$QT_INSTALL_LOCATION/$QT_VERSION/wasm_jspi
QT_TOOLCHAIN=$QT/lib/cmake/Qt6/qt.toolchain.cmake
QT_SRC_DOWNLOAD_LINK=https://download.qt.io/official_releases/qt/${QT_VERSION%.*}/$QT_VERSION/single/qt-everywhere-src-$QT_VERSION.tar.xz
QT_SRC_SHA256=cedb7a6dd4aec5d1c9d03df46028a523c9a274869528a6f3041667f47d14966f
QT_SRC=$STAGING_AREA/qt-everywhere-src-$QT_VERSION
QT_BUILD=$STAGING_AREA/qt-build-wasm-jspi
AQT_VENV=$STAGING_AREA/venv
JOBS=-j$(nproc)

CMAKE_DOWNLOAD_LINK=https://github.com/Kitware/CMake/releases/download/v4.4.5/cmake-4.4.5-linux-x86_64.tar.gz
CMAKE_BIN=$STAGING_AREA/cmake/bin/cmake

export CFLAGS="-pthread -fwasm-exceptions"
export CXXFLAGS="-pthread -fwasm-exceptions"

[ -f $EMSDK_ROOT/emsdk_env.sh ] && source $EMSDK_ROOT/emsdk_env.sh > /dev/null

CMAKE_OPTS=(\
	-DCMAKE_TOOLCHAIN_FILE=$EMSDK_CMAKE \
	-DCMAKE_PREFIX_PATH=$STAGING_AREA_DEPS \
	-DCMAKE_FIND_ROOT_PATH=$STAGING_AREA_DEPS \
	-DCMAKE_INSTALL_PREFIX=$STAGING_AREA_DEPS \
	-DCMAKE_BUILD_TYPE=Release \
	-DBUILD_SHARED_LIBS=OFF \
)

CMAKE="$CMAKE_BIN ${CMAKE_OPTS[*]}"
echo -- USING CMAKE COMMAND:
echo $CMAKE
echo -- USING QT: $QT

download_cmake() {
	echo "#######DOWNLOAD CMAKE#######"
	mkdir -p ${STAGING_AREA}
	pushd ${STAGING_AREA}
	if [ ! -d cmake ];then
		wget ${CMAKE_DOWNLOAD_LINK}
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
	[ -d 'libusb' ] || git clone --recursive https://github.com/libusb/libusb.git -b $LIBUSB_BRANCH libusb
	[ -d 'libxml2' ] || git clone --recursive https://gitlab.gnome.org/GNOME/libxml2.git -b $LIBXML2_BRANCH libxml2
	[ -d 'zstd' ] || git clone --recursive https://github.com/facebook/zstd.git -b $ZSTD_BRANCH zstd
	[ -d 'libiio' ] || git clone --recursive https://github.com/analogdevicesinc/libiio.git -b $LIBIIO_VERSION libiio
	[ -d 'fftw' ] || { wget $FFTW_DOWNLOAD_LINK && tar -xf fftw-$FFTW_VERSION.tar.gz && rm fftw-$FFTW_VERSION.tar.gz && mv fftw-$FFTW_VERSION fftw; }
	[ -d 'genalyzer' ] || git clone --recursive https://github.com/analogdevicesinc/genalyzer.git -b $GENALYZER_BRANCH genalyzer
	[ -d 'extra-cmake-modules' ] || git clone --recursive https://github.com/KDE/extra-cmake-modules.git -b $ECM_BRANCH extra-cmake-modules
	[ -d 'karchive' ] || git clone --recursive https://github.com/KDE/karchive.git -b $KARCHIVE_BRANCH karchive
	[ -d 'qcoro' ] || git clone --recursive https://github.com/qcoro/qcoro.git -b $QCORO_BRANCH qcoro
	[ -d 'KDDockWidgets' ] || git clone --recursive https://github.com/KDAB/KDDockWidgets.git -b $KDDOCK_BRANCH KDDockWidgets
	[ -d 'qwt' ] || git clone --recursive https://github.com/cseci/qwt.git -b $QWT_BRANCH qwt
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
		make install
	fi
	CURRENT_BUILD_CMAKE_OPTS=""
}

build_with_cmake_qt() {
	CURRENT_BUILD_CMAKE_OPTS="$CURRENT_BUILD_CMAKE_OPTS \
		-DCMAKE_TOOLCHAIN_FILE=$QT_TOOLCHAIN \
		-DQT_HOST_PATH=$QT_HOST \
		"
	build_with_cmake $1
}

build_with_autotools() {
	INSTALL=$1
	[ -z $INSTALL ] && INSTALL=ON
	git clean -xdf
	./bootstrap.sh || true
	emconfigure ./configure --host=wasm32-emscripten --prefix=$STAGING_AREA_DEPS $CURRENT_BUILD_CONFIGURE_OPTS
	make $JOBS
	if [ "$INSTALL" == "ON" ]; then
		make install
	fi
	CURRENT_BUILD_CONFIGURE_OPTS=""
}

install_packages() {
	sudo apt update
	sudo apt -y --no-install-recommends install \
		git wget curl ca-certificates xz-utils unzip \
		build-essential pkg-config autoconf automake libtool ninja-build \
		python3 python3-pip python3-venv \
		libgl1-mesa-dev libegl1 libxkbcommon-dev libfontconfig1 libdbus-1-3 libglib2.0-0
}

install_emsdk() {
	echo "#######INSTALL EMSDK#######"
	mkdir -p $STAGING_AREA
	[ -d $EMSDK_ROOT ] || git clone https://github.com/emscripten-core/emsdk.git $EMSDK_ROOT
	pushd $EMSDK_ROOT
	./emsdk install $EMSDK_VERSION
	./emsdk activate $EMSDK_VERSION
	popd
	source $EMSDK_ROOT/emsdk_env.sh > /dev/null
}

install_qt() {
	python3 -m venv $AQT_VENV
	$AQT_VENV/bin/pip install --no-cache-dir aqtinstall==3.3.0
	$AQT_VENV/bin/aqt install-qt --outputdir $QT_INSTALL_LOCATION linux desktop $QT_VERSION linux_gcc_64
}

build_qt() {
	echo "### Building Qt - version $QT_VERSION (wasm_jspi)"
	download_cmake
	mkdir -p $STAGING_AREA
	pushd $STAGING_AREA
	if [ ! -d $QT_SRC ]; then
		wget $QT_SRC_DOWNLOAD_LINK
		echo "$QT_SRC_SHA256  qt-everywhere-src-$QT_VERSION.tar.xz" | sha256sum -c -
		tar -xf qt-everywhere-src-$QT_VERSION.tar.xz && rm qt-everywhere-src-$QT_VERSION.tar.xz
	fi
	popd
	rm -rf $QT_BUILD
	mkdir -p $QT_BUILD
	pushd $QT_BUILD
	(
		unset CFLAGS CXXFLAGS
		export PATH=$(dirname $CMAKE_BIN):$PATH
		$QT_SRC/configure \
			-qt-host-path $QT_HOST \
			-platform wasm-emscripten \
			-prefix $QT \
			-feature-wasm-exceptions \
			-feature-wasm-jspi \
			-nomake tests \
			-nomake examples \
			-skip qtwebengine,qtmultimedia,qt3d,qtlocation,qtsensors,qtserialport,qtspeech,qtshadertools,qtcanvaspainter,qtquick3d,qtgraphs,qtdatavis3d,qtquick3dphysics,qtquickeffectmaker,qtlottie,qtremoteobjects,qtgrpc,qtscxml,qtwebview \
			-- \
			-DCMAKE_TOOLCHAIN_FILE=$EMSDK_CMAKE \
			-DQT_FEATURE_thread=ON
		cmake --build . --parallel
		cmake --install .
	)
	popd
}

build_libusb() {
	echo "### Building libusb - version $LIBUSB_BRANCH"
	pushd $STAGING_AREA/libusb
	CURRENT_BUILD_CONFIGURE_OPTS="\
		--disable-shared \
		--enable-static \
		--disable-udev \
		--disable-examples-build \
		--disable-tests-build \
		"
	CFLAGS="-O2 $CFLAGS" CXXFLAGS="-O2 $CXXFLAGS" build_with_autotools $1
	popd
}

build_libxml2() {
	echo "### Building libxml2 - version $LIBXML2_BRANCH"
	pushd $STAGING_AREA/libxml2
	CURRENT_BUILD_CMAKE_OPTS="\
		-DLIBXML2_WITH_HTTP=OFF \
		-DLIBXML2_WITH_ICONV=OFF \
		-DLIBXML2_WITH_ICU=OFF \
		-DLIBXML2_WITH_LZMA=OFF \
		-DLIBXML2_WITH_ZLIB=OFF \
		-DLIBXML2_WITH_PYTHON=OFF \
		-DLIBXML2_WITH_PROGRAMS=OFF \
		-DLIBXML2_WITH_TESTS=OFF \
		-DLIBXML2_WITH_MODULES=ON \
		-DLIBXML2_WITH_THREADS=ON \
		-DLIBXML2_WITH_HTML=ON \
		-DLIBXML2_WITH_SAX1=ON \
		-DLIBXML2_WITH_XPATH=ON \
		"
	build_with_cmake $1
	popd
}

build_zstd() {
	echo "### Building zstd - version $ZSTD_BRANCH"
	pushd $STAGING_AREA/zstd/build/cmake
	CURRENT_BUILD_CMAKE_OPTS="\
		-DZSTD_BUILD_STATIC=ON \
		-DZSTD_BUILD_SHARED=OFF \
		-DZSTD_BUILD_PROGRAMS=OFF \
		-DZSTD_BUILD_TESTS=OFF \
		-DZSTD_BUILD_CONTRIB=OFF \
		"
	build_with_cmake $1
	popd
}

# Two patches (in this folder) are applied to the libiio sources:
# - libiio-wasm-errno.patch adds wasm_linux_errno.h. libiio compares the error codes iiod sends against its E*
#   constants, and Emscripten's differ, so the header is force-included to make them the Linux ones.
# - libiio-wasm-network.patch replaces the socket code of network-unix.c (no linux-only syscalls, poll() loops
#   that work on WebSocket fds, errno conversion). Temporary: not needed once libiio has a native websocket backend.
build_libiio() {
	echo "### Building libiio - version $LIBIIO_VERSION"
	pushd $STAGING_AREA/libiio
	git reset --hard
	git clean -xdf
	patch -p1 < $SRC_SCRIPT/libiio-wasm-errno.patch
	patch -p1 < $SRC_SCRIPT/libiio-wasm-network.patch
	CURRENT_BUILD_CMAKE_OPTS="\
		-DENABLE_PACKAGING=OFF \
		-DWITH_TESTS=OFF \
		-DWITH_EXAMPLES=OFF \
		-DWITH_UTILS=OFF \
		-DWITH_MAN=OFF \
		-DWITH_GCOV=OFF \
		-DWITH_IIOD_EMU=OFF \
		-DWITH_EMU_BACKEND=OFF \
		-DWITH_LIBTINYIIOD=OFF \
		-DWITH_SERIAL_BACKEND=OFF \
		-DWITH_NETWORK_BACKEND=ON \
		-DWITH_USB_BACKEND=ON \
		-DWITH_XML_BACKEND=ON \
		-DWITH_ZSTD=ON \
		-DHAVE_DNS_SD=OFF \
		-DPTHREAD_LIBRARIES=-pthread \
		-DLIBUSB_LIBRARIES=$STAGING_AREA_DEPS/lib/libusb-1.0.a \
		-DLIBUSB_INCLUDE_DIR=$STAGING_AREA_DEPS/include/libusb-1.0 \
		-DLIBXML2_LIBRARIES=$STAGING_AREA_DEPS/lib/libxml2.a \
		-DLIBXML2_INCLUDE_DIR=$STAGING_AREA_DEPS/include/libxml2 \
		"
	CFLAGS="$CFLAGS -include $STAGING_AREA/libiio/wasm_linux_errno.h" build_with_cmake $1
	popd
}

build_fftw() {
	echo "### Building fftw - version $FFTW_VERSION"
	pushd $STAGING_AREA/fftw
	CURRENT_BUILD_CMAKE_OPTS="\
		-DBUILD_TESTS=OFF \
		-DDISABLE_FORTRAN=ON \
		-DENABLE_OPENMP=OFF \
		-DENABLE_THREADS=OFF \
		-DWITH_COMBINED_THREADS=OFF \
		-DENABLE_SSE=OFF \
		-DENABLE_AVX=OFF \
		-DENABLE_FLOAT=OFF \
		-DENABLE_LONG_DOUBLE=OFF \
		-DENABLE_QUAD_PRECISION=OFF \
		-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		"
	build_with_cmake $1
	popd
}

build_genalyzer() {
	echo "### Building genalyzer - branch $GENALYZER_BRANCH"
	pushd $STAGING_AREA/genalyzer
	CURRENT_BUILD_CMAKE_OPTS="\
		-DBUILD_TESTING=OFF \
		-DBUILD_TESTS_EXAMPLES=OFF \
		-DBUILD_DOC=OFF \
		-DBUILD_CSHARP_BINDING=OFF \
		-DGENALYZER_BUILD_FRAMEWORKS=ON \
		"
	CXXFLAGS="$CXXFLAGS -UEXPERIMENTAL_FILESYSTEM" build_with_cmake $1
	popd
}

build_ecm() {
	echo "### Building extra-cmake-modules (ECM) - version $ECM_BRANCH"
	pushd $STAGING_AREA/extra-cmake-modules
	CURRENT_BUILD_CMAKE_OPTS="-DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF"
	build_with_cmake $1
	popd
}

build_karchive () {
	echo "### Building karchive - version $KARCHIVE_BRANCH"
	embuilder build zlib
	pushd $STAGING_AREA/karchive
	CURRENT_BUILD_CMAKE_OPTS="\
		-DBUILD_TESTING=OFF \
		-DBUILD_QCH=OFF \
		-DBUILD_COVERAGE=OFF \
		-DWITH_BZIP2=OFF \
		-DWITH_LIBLZMA=OFF \
		-DWITH_OPENSSL=OFF \
		-DWITH_LIBZSTD=OFF \
		-DKF_IGNORE_PLATFORM_CHECK=ON \
		-DZLIB_INCLUDE_DIR=$EMSDK_ROOT/upstream/emscripten/cache/sysroot/include \
		-DZLIB_LIBRARY=$EMSDK_ROOT/upstream/emscripten/cache/sysroot/lib/wasm32-emscripten/libz.a \
		"
	build_with_cmake_qt $1
	popd
}

build_qcoro() {
	echo "### Building qcoro - version $QCORO_BRANCH"
	pushd $STAGING_AREA/qcoro
	CURRENT_BUILD_CMAKE_OPTS="\
		-DBUILD_TESTING=OFF \
		-DQCORO_BUILD_EXAMPLES=OFF \
		-DQCORO_BUILD_TESTING=OFF \
		-DQCORO_ENABLE_ASAN=OFF \
		-DQCORO_WITH_QML=OFF \
		-DQCORO_WITH_QTDBUS=OFF \
		-DQCORO_WITH_QTNETWORK=OFF \
		-DQCORO_WITH_QTQUICK=OFF \
		-DQCORO_WITH_QTTEST=OFF \
		-DQCORO_WITH_QTWEBSOCKETS=OFF \
		"
	build_with_cmake_qt $1
	popd
}

QT_WIDGETS_PRIVATE_CMAKE=$STAGING_AREA/qt-widgets-private.cmake
write_qt_widgets_private_cmake() {
	mkdir -p $STAGING_AREA
	echo 'find_package(Qt6 REQUIRED COMPONENTS WidgetsPrivate)' > $QT_WIDGETS_PRIVATE_CMAKE
}

build_kddock () {
	echo "### Building KDDockWidgets - version $KDDOCK_BRANCH"
	write_qt_widgets_private_cmake
	pushd $STAGING_AREA/KDDockWidgets

	CURRENT_BUILD_CMAKE_OPTS="\
		-DKDDockWidgets_QT6=ON \
		-DKDDockWidgets_FRONTENDS=qtwidgets \
		-DKDDockWidgets_STATIC=ON \
		-DKDDockWidgets_NO_SPDLOG=ON \
		-DKDDockWidgets_EXAMPLES=OFF \
		-DKDDockWidgets_TESTS=OFF \
		-DKDDockWidgets_DOCS=OFF \
		-DKDDockWidgets_PYTHON_BINDINGS=OFF \
		-DKDDockWidgets_X11EXTRAS=OFF \
		-DCMAKE_PROJECT_INCLUDE=$QT_WIDGETS_PRIVATE_CMAKE \
		"
	build_with_cmake_qt $1
	popd
}

build_qwt() {
	echo "### Building qwt - branch $QWT_BRANCH"
	pushd $STAGING_AREA/qwt
	git clean -xdf
	export DEPS_PREFIX=$STAGING_AREA_DEPS
	export QWT_LOCAL_PRI=$STAGING_AREA/qwt-wasm.pri
	cat > $QWT_LOCAL_PRI <<-'EOF'
	QWT_CONFIG -= QwtDll QwtDesigner QwtExamples QwtPlayground QwtTests QwtPkgConfig QwtFramework

	QMAKE_CFLAGS   += -pthread -fwasm-exceptions
	QMAKE_CXXFLAGS += -pthread -fwasm-exceptions

	QWT_INSTALL_PREFIX   = $$(DEPS_PREFIX)
	QWT_INSTALL_DOCS     = $${QWT_INSTALL_PREFIX}/doc
	QWT_INSTALL_HEADERS  = $${QWT_INSTALL_PREFIX}/include
	QWT_INSTALL_LIBS     = $${QWT_INSTALL_PREFIX}/lib
	QWT_INSTALL_FEATURES = $${QWT_INSTALL_PREFIX}/features
	EOF
	mkdir -p build/src build/classincludes
	pushd build/src
	$QT/bin/qmake ../../src/src.pro
	make $JOBS install
	popd
	pushd build/classincludes
	$QT/bin/qmake ../../classincludes/classincludes.pro
	make install
	popd
	popd
}

# Which Scopy packages/plugins go into the web build (all others stay off through DISABLE_ALL_PACKAGES)
SCOPY_PLUGIN_OPTS="\
	-DDISABLE_ALL_PACKAGES=ON \
	-DENABLE_PACKAGE_GENERIC-PLUGINS=ON \
	-DENABLE_PLUGIN_DATALOGGER=ON \
	-DENABLE_PLUGIN_DAC=ON \
	-DENABLE_PLUGIN_REGMAP=OFF \
	-DENABLE_PLUGIN_JESDSTATUS=OFF \
	-DENABLE_PLUGIN_DCDEBUGGER=OFF \
	"

# Debugging aids (runtime checks, function names in stack traces); set to an empty string for a release-like build
SCOPY_DEBUG_FLAGS=${SCOPY_DEBUG_FLAGS--sASSERTIONS=1 --profiling-funcs}

build_scopy() {
	echo "### Building scopy"
	git config --global --add safe.directory $SRC_DIR
	download_cmake
	write_qt_widgets_private_cmake
	LIBIIO_BUILD=$STAGING_AREA/libiio/build
	# libiio and its link dependencies, as one list
	IIO_LINK_LIBS="$LIBIIO_BUILD/libiio.a;$LIBIIO_BUILD/libiiod-responder.a;$STAGING_AREA_DEPS/lib/libusb-1.0.a;$STAGING_AREA_DEPS/lib/libxml2.a;$STAGING_AREA_DEPS/lib/libzstd.a"
	# genalyzer is static: its C++ implementation and FFTW have to be linked as well
	GENALYZER_LINK_LIBS="$STAGING_AREA_DEPS/lib/libgenalyzer.a;$STAGING_AREA_DEPS/lib/libgenalyzer_plus_plus.a;$STAGING_AREA_DEPS/lib/libfftw3.a"
	pushd $SRC_DIR
	BUILD_FOLDER=$PWD/build
	rm -rf $BUILD_FOLDER
	# --preload-file needs a non-empty folder even for CMake's configure-time test links; the build fills it
	mkdir -p $BUILD_FOLDER/style && touch $BUILD_FOLDER/style/.placeholder
	cd $BUILD_FOLDER
	# link flags: embind (needed by libusb's WebUSB backend), the embind coroutine helper override (see the file),
	# the proxy hook for the sockets, the settings persistence (IndexedDB) and the style folder
	LDFLAGS="-lembind -lidbfs.js \
		--js-library $WASM_DIR/emval_coro_no_jspi.js \
		--pre-js $WASM_DIR/settings_persistence.js \
		--post-js $WASM_DIR/websocket_proxy.js \
		--preload-file $BUILD_FOLDER/style@/style \
		$SCOPY_DEBUG_FLAGS" \
	$CMAKE \
		-DCMAKE_TOOLCHAIN_FILE=$QT_TOOLCHAIN \
		-DQT_HOST_PATH=$QT_HOST \
		-DSCOPY_LIBIIO_VERSION=1 \
		-DIIO_V1_INCLUDE_DIR=$STAGING_AREA/libiio/include \
		-DIIO_V1_LIBRARY="$IIO_LINK_LIBS" \
		-DIIO_V1_LIBRARY_IS_V1=ON \
		-DGENALYZER_LIB="$GENALYZER_LINK_LIBS" \
		-DQWT_INCLUDE_DIRS=$STAGING_AREA_DEPS/include \
		-DQWT_LIBRARIES=$STAGING_AREA_DEPS/lib/libqwt.a \
		-DWITH_PYTHON=OFF \
		-DWITH_LIBSERIALPORT=OFF \
		-DENABLE_TESTING=OFF \
		-DENABLE_TRANSLATION=OFF \
		-DCMAKE_PROJECT_INCLUDE=$QT_WIDGETS_PRIVATE_CMAKE \
		$SCOPY_PLUGIN_OPTS \
		../
	make $JOBS
	popd
}

# serves the build with the headers SharedArrayBuffer needs (COOP/COEP), on http://localhost:8096/scopy.html
serve() {
	emrun --no_browser --hostname 0.0.0.0 --port 8096 $SRC_DIR/build/scopy.html
}

#
# Helper functions
#

build_deps(){
	clone
	build_libusb ON
	build_libxml2 ON
	build_zstd ON
	build_libiio ON
	build_fftw ON
	build_genalyzer ON
	build_ecm ON
	build_karchive ON
	build_qcoro ON
	build_kddock ON
	build_qwt ON
}

configure_system(){
	install_packages
	install_emsdk
	install_qt
	build_qt
	build_deps
}

for arg in $@; do
	$arg
done
