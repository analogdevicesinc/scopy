#!/bin/bash

if [ "$CI_SCRIPT" == "ON" ];
	then
		set -ex
		export WORKDIR=$HOME
		SRC_FOLDER=$WORKDIR/scopy
	else
		set -x
		# Overridable: `git rev-parse --show-toplevel` resolves symlinks/junctions to the real
		# path, which defeats a junction used to give the build a space-free source path. CI
		# takes the branch above and never sets this, so CI behaviour is unchanged.
		SRC_FOLDER=${SRC_FOLDER:-$(git rev-parse --show-toplevel)}
		# Overridable so the iio-emu checkout and build tree can live outside the source tree
		# (WORKDIR defaults to the repo root, which otherwise gets an iio-emu/ clone dropped in it).
		export WORKDIR=${WORKDIR:-$SRC_FOLDER}
fi

BUILD_TARGET=x86_64
ARCH_BIT=64

USE_STAGING=OFF

SCRIPT_DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )
source $SCRIPT_DIR/mingw_toolchain.sh $USE_STAGING

INSTALL_FOLDER=$STAGING_AREA/scopy-install
# Overridable for the same reason as STAGING_AREA (see mingw_toolchain.sh). CI sets nothing.
BUILD_FOLDER=${BUILD_FOLDER:-$WORKDIR/build_$ARCH}
ARTIFACT_FOLDER=$SRC_FOLDER/artifacts
export DEST_FOLDER=$ARTIFACT_FOLDER/scopy-$ARCH
DEBUG_FOLDER=$ARTIFACT_FOLDER/debug-$ARCH
EMU_BUILD_FOLDER=$WORKDIR/iio-emu/build
DRIVER_FOLDER=$DEST_FOLDER/drivers

# Download $1 into the current folder. swdownloads.analog.com sometimes answers 403 to CI
# runners, so retry transient errors, and stop the script if the file still can't be fetched.
download_file() {
	local url=$1
	local file=$(basename $url)
	wget --tries=5 --waitretry=15 --retry-on-http-error=403,429,500,502,503,504 -O $file $url \
		|| { rm -f $file; echo "ERROR: download failed: $url"; exit 1; }
}

download_tools() {
	mkdir -p $STAGING_AREA
	# wget2 is no longer packaged for MINGW64; the MSYS wget does the same job here.
	pacman -Q wget > /dev/null || pacman -S --noconfirm wget

	pushd $STAGING_AREA
	if [ ! -f windres.exe ]; then
		download_file https://swdownloads.analog.com/cse/build/windres.exe.gz
		gunzip windres.exe.gz || exit 1
	fi

	if [ ! -f dpinst.zip ]; then
		download_file https://swdownloads.analog.com/cse/m1k/drivers/dpinst.zip
		unzip "dpinst.zip" || exit 1
	fi

	if [ ! -f dfu-util.zip ]; then
		download_file https://swdownloads.analog.com/cse/m1k/drivers/dfu-util.zip
		unzip "dfu-util.zip" || exit 1
	fi

	if [ ! -f cv2pdb-dlls.zip ]; then
		download_file https://swdownloads.analog.com/cse/scopydeps/cv2pdb-dlls.zip
		unzip "cv2pdb-dlls.zip" || exit 1
	fi

	if [ ! -f wdf-coinstaller.zip ]; then
		download_file https://swdownloads.analog.com/cse/m1k/drivers/wdf-coinstaller.zip
		unzip "wdf-coinstaller.zip" || exit 1
	fi
	popd
}


build_scopy(){
	echo "### Building Scopy - libiio v$SCOPY_LIBIIO_VERSION"
	download_cmake
	[ -f $HOME/build-status ] && cp $HOME/build-status $SRC_FOLDER/build-status
	mkdir -p $BUILD_FOLDER
	cd $BUILD_FOLDER

	# ADC must be explicitly OFF: the gr-util skip in the top-level CMakeLists tests
	# `DEFINED ENABLE_PLUGIN_ADC AND NOT ENABLE_PLUGIN_ADC`, so the value must come from the command
	# line. Miss it and gr-util still configures, and its find_package(Gnuradio 3.10 REQUIRED) fails.
	LIBIIO_CMAKE_OPTS="-DSCOPY_LIBIIO_VERSION=$SCOPY_LIBIIO_VERSION"
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		LIBIIO_CMAKE_OPTS="$LIBIIO_CMAKE_OPTS \
			-DIIO_INCLUDE_DIRS=$LIBIIO_V0_PREFIX_CMAKE/include \
			-DIIO_LIBRARIES=$LIBIIO_V0_PREFIX_CMAKE/lib/libiio.dll.a \
			-DCMAKE_PREFIX_PATH=$LIBIIO_V0_PREFIX_CMAKE;$STAGING_DIR_CMAKE;$STAGING_DIR_CMAKE/lib/cmake;$QT \
			"
	fi
	$CMAKE $RC_COMPILER_OPT \
				-DENABLE_TESTING=OFF -DCMAKE_INSTALL_PREFIX=$INSTALL_FOLDER \
				-DENABLE_ALL_PACKAGES=ON \
				-DENABLE_PLUGIN_ADC=OFF \
				-DENABLE_PACKAGE_M2K=OFF \
				-DWITH_SIGROK=OFF \
				-DWITH_PYTHON=OFF \
				$LIBIIO_CMAKE_OPTS \
				$SRC_FOLDER
	$MAKE_BIN $JOBS
	ls -la $BUILD_FOLDER
}

# libiio v0 emulator (libtinyiiod based). libiio v1 builds ship iiod-emu, built with libiio itself.
build_iio-emu(){
	echo "### Building IIO-EMU"
	download_cmake
	if [ ! -d "$WORKDIR/iio-emu" ]; then
		git clone https://github.com/analogdevicesinc/iio-emu $WORKDIR/iio-emu
	fi

	mkdir -p $EMU_BUILD_FOLDER
	cd $EMU_BUILD_FOLDER
	CPATH=$LIBIIO_V0_PREFIX/include${CPATH:+:$CPATH} \
	PKG_CONFIG_PATH=$LIBIIO_V0_PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH} \
		$CMAKE $V0_CMAKE_OPTS -DBUILD_TOOLS=ON ../
	$MAKE_BIN $JOBS

	pushd $WORKDIR/iio-emu
	echo "$(basename -a "$(git config --get remote.origin.url)") - $(git rev-parse --abbrev-ref HEAD) - $(git rev-parse --short HEAD)" >> $BUILD_STATUS_FILE
	popd
}

bundle_drivers(){
	echo "### Bundling drivers"

	if [ ! -d "$WORKDIR/plutosdr-m2k-drivers-win" ]; then
		git clone https://github.com/analogdevicesinc/plutosdr-m2k-drivers-win $WORKDIR/plutosdr-m2k-drivers-win
	fi

	mkdir -p $DRIVER_FOLDER
	cp -R $WORKDIR/plutosdr-m2k-drivers-win/* $DRIVER_FOLDER
	cp -R $STAGING_AREA/wdf-coinstaller/* $DRIVER_FOLDER/
	if [[ $ARCH_BIT == "64" ]]; then
		cp -R $STAGING_AREA/dfu-util-static-amd64.exe $DRIVER_FOLDER/dfu-util.exe
		cp -R $STAGING_AREA/dpinst_amd64.exe $DRIVER_FOLDER/dpinst.exe
	else
		cp -R $STAGING_AREA/dfu-util-static.exe $DRIVER_FOLDER/dfu-util.exe
		cp -R $STAGING_AREA/dpinst.exe $DRIVER_FOLDER/dpinst.exe
	fi
}


deploy_app(){
	echo "### Deploying application and dependencies"

	rm -rf $INSTALL_FOLDER
	pushd $BUILD_FOLDER
	make $JOBS install
	popd

	rm -rf $DEST_FOLDER
	mkdir -p $DEST_FOLDER

	cp -v $INSTALL_FOLDER/bin/Scopy.exe $DEST_FOLDER/
	cp -v $INSTALL_FOLDER/bin/Scopy-console.exe $DEST_FOLDER/
	cp -v $INSTALL_FOLDER/bin/qt.conf $DEST_FOLDER/
	# Emulator: iiod-emu (from libiio v1, copied with the libiio v1 DLLs below) or iio-emu (libiio v0)
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		cp -v $EMU_BUILD_FOLDER/iio-emu.exe $DEST_FOLDER/
		cp -v $EMU_BUILD_FOLDER/tools/iio-emu_gen_xml.exe $DEST_FOLDER/
	fi

	$QT/bin/windeployqt6.exe \
		--dir $DEST_FOLDER \
		--no-translations \
		--no-system-d3d-compiler \
		--no-compiler-runtime \
		--no-quick-import \
		--opengl \
		--printsupport \
		$DEST_FOLDER/Scopy.exe

	# Manually copy the missing dynamic Qt6 libraries
	cp -v $QT/bin/Qt6OpenGLWidgets.dll $DEST_FOLDER/
	cp -v $QT/bin/Qt6Qml.dll $DEST_FOLDER/
	cp -v $QT/bin/Qt6Xml.dll $DEST_FOLDER/

	cp -vr $INSTALL_FOLDER/lib/libscopy*.dll $DEST_FOLDER
	cp -vr $INSTALL_FOLDER/lib/scopy/* $DEST_FOLDER

	# Run windeployqt on plugin DLLs to resolve transitive Qt deps not covered by Scopy.exe.
	# --no-compiler-runtime: do NOT let windeployqt deposit Qt's bundled compiler runtime
	# (libwinpthread/libstdc++/libgcc). The correct /mingw64 runtime is copied later via
	# mingw_dll_deps; a Qt-bundled libwinpthread can lag the /mingw64 one (it historically
	# lacked nanosleep64) and shadowing it breaks plugin loads with "The specified procedure
	# could not be found".
	find $DEST_FOLDER/packages -name "*.dll" -exec $QT/bin/windeployqt6.exe --dir $DEST_FOLDER --no-translations --no-compiler-runtime {} +
	cp -vr $INSTALL_FOLDER/resources $DEST_FOLDER
	cp -v $STAGING_DIR/bin/sigrok-cli.exe $DEST_FOLDER/
	cp -vr $STAGING_DIR/share/libsigrokdecode/decoders $DEST_FOLDER/
	mkdir -p $DEST_FOLDER/lib
	cp -r $STAGING_DIR/lib/python3.* $DEST_FOLDER/lib/
	rm -vfr $(find $DEST_FOLDER -name "*.dll.a" -type f)

	cp -vr  $QT/plugins/renderers $DEST_FOLDER/
	cp -vr  $QT/plugins/sceneparsers $DEST_FOLDER/

	pushd $STAGING_DIR/bin
	source $SRC_FOLDER/ci/windows/mingw_dll_deps
	cp -vn "${DLL_DEPS[@]}" $DEST_FOLDER/
	popd

	# libiio, the libraries built on it and the iio_* utilities: libiio v1 from STAGING_DIR, libiio v0 from
	# LIBIIO_V0_PREFIX. Copied before anything else could bring a libiio of the other version.
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		pushd $LIBIIO_V0_PREFIX/bin
		cp -vn "${LIBIIO_V0_DLL_DEPS[@]}" $DEST_FOLDER/
	else
		pushd $STAGING_DIR/bin
		cp -vn "${LIBIIO_V1_DLL_DEPS[@]}" iiod-emu.exe $DEST_FOLDER/
	fi
	cp -nv iio_*.exe $DEST_FOLDER/
	popd

	if [ "$USE_STAGING" == "ON" ]; then
		cp -v $STAGING_DIR/bin/libgenalyzer.dll $DEST_FOLDER/ || echo "Warning: genalyzer DLL not found in staging"
	else
		cp -v /$MINGW_VERSION/bin/libgenalyzer.dll $DEST_FOLDER/ || echo "Warning: genalyzer DLL not found in system"
	fi

	cp $BUILD_FOLDER/windows/scopy-$ARCH_BIT.iss $DEST_FOLDER
	cp $SRC_FOLDER/LICENSE $DEST_FOLDER/LICENSE.txt

	bundle_drivers
}


extract_debug_symbols(){
	echo "### Duplicating unstripped bundle"
	rm -rf $DEBUG_FOLDER
	mkdir -p $DEBUG_FOLDER
	cp -r $DEST_FOLDER/* $DEBUG_FOLDER/

	echo "### Stripping bundle for installer"
	/$MINGW_VERSION/bin/strip.exe --verbose --strip-debug --strip-unneeded $(find $DEST_FOLDER -name "*.exe" -type f)
	/$MINGW_VERSION/bin/strip.exe --verbose --strip-debug --strip-unneeded $(find $DEST_FOLDER -name "*.dll" -type f)
}

create_installer() {
	echo "### Creating installer"
	pushd $ARTIFACT_FOLDER
	PATH="/c/innosetup:/c/Program Files (x86)/Inno Setup 6:$PATH"
	iscc //p $BUILD_FOLDER/windows/scopy-$ARCH_BIT.iss

	if [ "$CI_SCRIPT" == "ON" ]; then
		mv $WORKDIR/scopy-$ARCH_BIT-setup.exe $ARTIFACT_FOLDER
		zip scopy-$ARCH_BIT-setup.zip scopy-$ARCH_BIT-setup.exe
		pushd $DEBUG_FOLDER
		zip -r $ARTIFACT_FOLDER/debug-x86_64.zip .
		popd
		pushd $DEST_FOLDER
		zip -r $ARTIFACT_FOLDER/scopy-x86_64.zip .
		popd
	else
		mv $WORKDIR/scopy-$ARCH_BIT-setup.exe $ARTIFACT_FOLDER
	fi

	ls -la $ARTIFACT_FOLDER
	echo "Done. Artifacts generated in $ARTIFACT_FOLDER"
	popd
}

move_tools(){
	[ -d /home/docker/staging ] && mv /home/docker/staging $STAGING_AREA || echo "Staging folder not found or already moved"
	if [ ! -d $STAGING_AREA ]; then
		echo "Missing tools folder, downloading now"
		download_tools
	fi
}

run_workflow(){
	# Not "&& move_tools || download_tools": bash ignores set -e inside functions called from such a
	# list, so a failed download would not stop the script.
	if [ "$CI_SCRIPT" == "ON" ]; then move_tools; else download_tools; fi
	build_scopy
	if [ "$SCOPY_LIBIIO_VERSION" == "0" ]; then
		build_iio-emu
	fi
	deploy_app
	extract_debug_symbols
	create_installer
}

for arg in $@; do
	$arg
done
