#!/usr/bin/bash.exe

set -ex
export WORKFOLDER=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

BUILD_STATUS_FILE=$WORKFOLDER/build-status

# Shared Qt and Qt-dependent library versions. The docker image build has no repo, so
# create_docker_image.sh copies versions.sh next to this script.
if [ -f "$WORKFOLDER/../versions.sh" ]; then
	source "$WORKFOLDER/../versions.sh"
else
	source "$WORKFOLDER/versions.sh"
fi

LIBUSB_BRANCH=v1.0.30
LIBSERIALPORT_BRANCH=master
LIBIIO_VERSION=v1.0.0
LIBIIO_V0_VERSION=v0.26
LIBAD9361_BRANCH=main
LIBAD9361_V0_BRANCH=libad9361-iio-v0
# libad9166-iio: the main branch targets libiio v1; it is built against libiio v0.26, so this pin is required.
LIBAD9166_BRANCH=libad9166-iio-v0
LIBM2K_BRANCH=libiio-v1
LIBM2K_V0_BRANCH=main
LIBSNDFILE_BRANCH=1.2.2
QWT_BRANCH=qwt-multiaxes-updated
LIBTINYIIOD_BRANCH=v0.1
GENALYZER_BRANCH=main
LIBSIGROKDECODE_BRANCH=master
LIBSIGROK_BRANCH=master
SIGROKCLI_BRANCH=master


# Overridable so a local build can keep multi-GB dep checkouts out of a synced/space-containing
# source tree. CI sets nothing, so the default is unchanged.
STAGING_AREA=${STAGING_AREA:-$WORKFOLDER/staging}
MINGW_VERSION=mingw64
ARCH=x86_64

QT=C:/Qt/${QT_VERSION}/mingw_64

USE_STAGING=$1
if [ ! -z "$USE_STAGING" ] && [ "$USE_STAGING" == "ON" ]
	then
		echo -- USING STAGING FOLDER: $STAGING_AREA_DEPS
		export USE_STAGING="ON"
		export STAGING_AREA_DEPS=$STAGING_AREA/dependencies
		export STAGING_DIR=${WORKFOLDER}/${STAGING_AREA_DEPS}/${MINGW_VERSION}
		export PACMAN="pacman -r $STAGING_DIR --noconfirm --needed"
	else
		echo -- NO STAGING: INSTALLING IN SYSTEM
		export USE_STAGING="OFF"
		export STAGING_DIR=/${MINGW_VERSION}
		export PACMAN="pacman --noconfirm --needed"
fi

RC_COMPILER_OPT="-DCMAKE_RC_COMPILER=/mingw64/bin/windres.exe"

PATH="/bin:$STAGING_DIR/bin:$WORKFOLDER/cv2pdb:/c/Program Files (x86)/Inno Setup 6:/c/innosetup/:/bin:/usr/bin:${STAGING_DIR}/bin:/c/Program\ Files/Git/cmd:/c/Windows/System32:/c/Program\ Files/Appveyor/BuildAgent:$PATH"

QMAKE=${QT}/bin/qmake6.exe
PKG_CONFIG_PATH=$STAGING_DIR/lib/pkgconfig
CC=${STAGING_DIR}/bin/${ARCH}-w64-mingw32-gcc.exe
CXX=${STAGING_DIR}/bin/${ARCH}-w64-mingw32-g++.exe

JOBS="-j4"
MAKE_BIN=/usr/bin/make.exe
MAKE_CMD="$MAKE_BIN $JOBS"

export CMAKE_GENERATOR="Unix Makefiles"

export CMAKE_OPTS=( \
	-DCMAKE_BUILD_TYPE=RelWithDebInfo \
	-DCMAKE_VERBOSE_MAKEFILE=ON \
	-DCMAKE_C_COMPILER:FILEPATH=${CC} \
	-DCMAKE_CXX_COMPILER:FILEPATH=${CXX} \
	-DCMAKE_MAKE_PROGRAM:FILEPATH=${MAKE_BIN} \
	-DPKG_CONFIG_EXECUTABLE=${STAGING_DIR}/bin/pkg-config.exe \
	-DCMAKE_MODULE_PATH=$STAGING_DIR \
	-DCMAKE_PREFIX_PATH=$STAGING_DIR\;$STAGING_DIR/lib/cmake\;$QT \
	-DCMAKE_STAGING_PREFIX=$STAGING_DIR \
	-DCMAKE_INSTALL_PREFIX=$STAGING_DIR \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
)

export CMAKE="${STAGING_AREA}/cmake/bin/cmake ${CMAKE_OPTS[@]} "

# libiio API Scopy is built against: 1 (default) or 0. Same image serves both, see LIBIIO_V0_PREFIX.
SCOPY_LIBIIO_VERSION=${SCOPY_LIBIIO_VERSION:-1}

# libiio v0 and the dependencies built on it live in their own prefix (same layout as the Linux builds). On
# Windows this is required, not just tidy: libiio v0 and the libiio v1 compat layer are both libiio.dll, so they
# cannot share a bin folder (libiio v1 itself is libiio1.dll). The *_CMAKE paths are Windows-form for the native
# cmake.exe; the posix LIBIIO_V0_PREFIX is for the shell and environment variables.
if [ "$USE_STAGING" == "ON" ]; then
	LIBIIO_V0_PREFIX=$STAGING_AREA_DEPS/libiio-v0
else
	LIBIIO_V0_PREFIX=/opt/libiio-v0
fi
LIBIIO_V0_PREFIX_CMAKE=$(cygpath -m $LIBIIO_V0_PREFIX)
STAGING_DIR_CMAKE=$(cygpath -m $STAGING_DIR)
# The v0 prefix is searched first so its libiio (iio.h, libiio.dll.a) is picked over libiio v1.
V0_CMAKE_OPTS="\
	-DCMAKE_INSTALL_PREFIX=$LIBIIO_V0_PREFIX_CMAKE \
	-DCMAKE_STAGING_PREFIX=$LIBIIO_V0_PREFIX_CMAKE \
	-DCMAKE_PREFIX_PATH=$LIBIIO_V0_PREFIX_CMAKE;$STAGING_DIR_CMAKE;$STAGING_DIR_CMAKE/lib/cmake;$QT \
	-DCMAKE_LIBRARY_PATH=$LIBIIO_V0_PREFIX_CMAKE/lib \
	"


AUTOCONF_OPTS="--prefix=$STAGING_DIR \
	--host=${ARCH}-w64-mingw32 \
	--enable-shared \
	--disable-static"

echo -- BUILD_STATUS_FILE:$BUILD_STATUS_FILE
echo -- MAKE_BIN:$MAKE_BIN
echo -- STAGING_DIR:$STAGING_DIR
echo -- STAGING_AREA:$STAGING_AREA
echo -- MINGW_VERSION:$MINGW_VERSION
echo -- TARGET ARCH:$ARCH
echo -- QT:$QT
echo -- PATH:$PATH
echo -- USING CMAKE COMMAND
echo $CMAKE
echo

download_cmake() {
	echo "#######DOWNLOAD CMAKE#######"
	mkdir -p ${STAGING_AREA}
	pushd ${STAGING_AREA}
	if [ ! -d cmake ];then
		wget https://github.com/Kitware/CMake/releases/download/v4.1.1/cmake-4.1.1-windows-x86_64.zip
		unzip cmake*.zip && rm cmake*.zip && mv cmake* cmake
	else
		echo "Cmake already downloaded"
	fi
	popd
}
