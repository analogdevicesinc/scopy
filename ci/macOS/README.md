# macOS CI Directory

## Overview

This directory contains scripts for building Scopy on macOS. The build process uses Homebrew for dependency management and creates a DMG installer for distribution.

### Scripts

#### `macos_config.sh`- Configuration file for macOS builds

#### `build_azure_macos.sh`- Main build script for Azure Pipelines

#### `install_macos_deps.sh`- Installs macOS build dependencies

#### `install_brew_packages.sh`- Homebrew package list and install logic (sourced by `install_macos_deps.sh`)

#### `before_install_lib.sh`- Pre-installation setup for libraries (not used anymore)

#### `package_darwin.sh`- Creates the macOS DMG installer

## Build Process

### Prerequisites

- **Homebrew**: Package manager for macOS. Can be installed from here, [Homebrew Installation](https://docs.brew.sh/Installation).

### Build Steps

1. **Setup the environment and install the dependencies**:

   ```bash
      ./install_macos_deps.sh
   ```

   This will install packages using brew, so you will have to make sure that you have brew installed on the machine. The rest of the dependencies that can’t be found on brew will be built from the source files.

2. **Build Scopy**:

   ```bash
      ./build_azure_macos.sh
   ```

3. **Create Installer**:

   ```bash
      ./package_darwin.sh
   ```

   To run the application, the final step is linking the dependencies to the Scopy binary, enabling the operating system to locate them at runtime.

   This process is handled by a script that manages both the linking and packaging. Once the script completes, inside the build folder, it generates a file named Scopy.app, which can be opened either by running “open Scopy.app” in the terminal or by double-clicking it in the file explorer.

## Output

- **Scopy.app**: macOS application bundle
- **Scopy.dmg**: Distributable disk image installer

## CI Integration

- Built on GitHub Actions: See `.github/workflows/macosbuild.yml`

### Caching

The workflow caches two things with `actions/cache`, on every runner (ARM and Intel):

- **Homebrew kegs** (`~/brew-kegs`): the formulae `install_brew_packages.sh` installs or upgrades. Keyed on the runner image (`ImageOS`, `ImageVersion`) and `install_brew_packages.sh` only, so changes to the rest of the macOS scripts keep the Homebrew cache. On a hit `brew update`/`brew install` are skipped and the kegs are linked back into the Cellar.
- **Intel runners** skip `brew update`: Homebrew stopped building x86_64 bottles in Sept 2026, so newer formulae would compile from source. Intel installs the runner image's formula versions, which still have bottles.
- **Built dependencies** (`staging/dependencies`): keyed on the libiio version, the Homebrew key, `ci/versions.sh`, `macos_config.sh` and the upstream commits resolved by `deps_cache_key.sh`. On a hit clone and `build_deps` are skipped.

Changing either script or a pinned ref produces a new key, so the cache rebuilds automatically.

## Notes

- Qt is installed with aqtinstall; the Qt and aqtinstall versions are set in `ci/versions.sh`, shared by all platforms
- Minimum supported macOS is 14.4 (Qt 6.12 requirement)
- Only x86_64 architecture is currently supported
- Apple Silicon (M1/M2) support is provided by [Rosetta](https://support.apple.com/en-us/102527)
- All dependencies must be built with same architecture
