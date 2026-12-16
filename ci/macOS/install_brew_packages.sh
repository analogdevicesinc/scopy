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

# Homebrew packages for the macOS build. Sourced by install_macos_deps.sh.
# The Homebrew cache key in .github/workflows/macosbuild.yml hashes only this file,
# so changes elsewhere in the macOS scripts do not invalidate the Homebrew cache.

# GitHub Actions cache (see .github/workflows/macosbuild.yml): the workflow restores these and sets the *_CACHE_HIT vars
BREW_KEGS_DIR=$HOME/brew-kegs

# Qt6 via aqtinstall -- no Homebrew Qt package needed
# ghr is deliberately absent: it was never invoked (releases use actions/upload-artifact)
# and it has no x86_64 bottle, so on Intel it source-builds its `go` build dependency.
PACKAGES="pkg-config cmake fftw bison gettext autoconf automake libzip glib libusb doxygen wget gnu-sed dylibbundler libxml2 zstd"

# Copy every keg added or upgraded since BREW_BEFORE into BREW_KEGS_DIR, so the workflow can cache it
save_brew_kegs() {
	local prefix f keg
	prefix=$(brew --prefix)
	rm -rf $BREW_KEGS_DIR
	mkdir -p $BREW_KEGS_DIR
	touch $BREW_KEGS_DIR/formulae.txt
	for f in $(comm -13 <(echo "$BREW_BEFORE" | sort) <(brew list --formula --versions | sort) | cut -d ' ' -f 1); do
		keg=$(cd $prefix/opt/$f && pwd -P)
		mkdir -p $BREW_KEGS_DIR/$f
		cp -a $keg $BREW_KEGS_DIR/$f/
		# keg-only formulae are not linked, so restore links only what brew linked here
		if [ -L $prefix/var/homebrew/linked/$f ]; then
			echo "$f linked" >> $BREW_KEGS_DIR/formulae.txt
		else
			echo "$f" >> $BREW_KEGS_DIR/formulae.txt
		fi
	done
	cat $BREW_KEGS_DIR/formulae.txt
}

# Put the cached kegs back into the Cellar and recreate their opt/ and prefix links
restore_brew_kegs() {
	local prefix f linked keg
	prefix=$(brew --prefix)
	while read -r f linked <&3; do
		brew unlink $f 2>/dev/null || true
		rm -rf $prefix/Cellar/$f
		cp -a $BREW_KEGS_DIR/$f $prefix/Cellar/
		keg=$(ls $prefix/Cellar/$f)
		ln -sfn ../Cellar/$f/$keg $prefix/opt/$f
		if [ "$linked" == "linked" ]; then
			brew link --overwrite $f
		fi
	done 3< $BREW_KEGS_DIR/formulae.txt
}

install_packages() {

	# Workaround: Homebrew fails to upgrade Python's 2to3 due to conflicting symlinks  https://github.com/actions/runner-images/issues/6817
	rm -v /usr/local/bin/2to3* || true
	rm -v /usr/local/bin/idle3* || true
	rm -v /usr/local/bin/pydoc3* || true
	rm -v /usr/local/bin/python3* || true
	rm -v /usr/local/bin/python3-config || true
	rm -v /usr/local/bin/pip3.13 || true

	# uninstall cmake before installing other dependencies https://github.com/actions/runner-images/issues/12912
	brew uninstall --force cmake || true

	# macOS version gate: libtool is only appended to PACKAGES above macOS 12 (see below)
	macos_version=$(sw_vers -productVersion)
	major_version=$(echo "$macos_version" | cut -d '.' -f 1)

	if [ "$major_version" -gt 12 ]; then
		# Workaround: Install or update libtool package only if macOS version is greater than 12
		# Note: libtool (v2.4.7) is pre-installed by default, but it can be updated to v2.5.3
		PACKAGES="$PACKAGES libtool"
	fi

	if [ "${BREW_CACHE_HIT}" == "true" ]; then
		echo "Restoring cached Homebrew kegs (skipping update/install)..."
		export HOMEBREW_NO_AUTO_UPDATE=1
		restore_brew_kegs
	else
		echo "Installing packages fresh..."
		BREW_BEFORE=$(brew list --formula --versions)

		if [ "$(uname -m)" == "x86_64" ]; then
			# Homebrew 7.0.0 (Sept 2026) moved Intel to Tier 3 and stopped building x86_64 bottles:
			# any formula newer than the runner image's compiles from source (cmake 16 min,
			# python 12 min, ~70 min in total), which pushed the Intel jobs past the timeout.
			# Without `brew update`, brew installs the image's formula versions, which still have bottles.
			echo "Intel runner: skipping brew update, installing the runner image's bottled versions"
			export HOMEBREW_NO_AUTO_UPDATE=1
			export HOMEBREW_NO_INSTALL_UPGRADE=1
		else
			brew update
		fi

		if [ "$major_version" -gt 12 ]; then
			brew pin xcodes 2>/dev/null || true
			# No `brew upgrade` here on purpose: it upgraded every outdated package on the
			# runner image (41 on Intel, 29 on ARM), not just Scopy's. Homebrew stopped
			# building x86_64 bottles in Sept 2026, so 29 of those compiled from source on
			# Intel -- node@22 took 46 min and llvm@22 was still building when the 120 min
			# timeout killed the job. Scopy links none of them. See tasks/ci-macos-updates.md.
		fi

		brew install --overwrite --display-times $PACKAGES 2>&1 | grep -v "already installed and up-to-date"

		if [ "${GITHUB_ACTIONS}" == "true" ]; then
			save_brew_kegs
		fi
	fi

	pip3 install --break-system-packages mako
}
