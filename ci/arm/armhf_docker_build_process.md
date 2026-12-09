Stage 1 — Create sysroot tarball from Kuiper image (natively on an armhf Pi)

  This extracts the Kuiper armhf rootfs, chroots into it, installs all -dev packages, and produces sysroot-armhf.tar.gz.
  On an armhf host (e.g. a Raspberry Pi 4 running ADI Kuiper 32-bit) the chroot is native, so no qemu or binfmt is needed.
  The Pi needs ~15GB free (image + sysroot + tarball); the image copy can be deleted after extract_sysroot.

  # 1a. On the host — copy the scripts and the Kuiper image to the Pi
  cd ~/claude/scopy/ci/arm
  rsync -av create_sysroot_armhf.sh inside_chroot_armhf_qt6.sh image_ADI-Kuiper-Linux-armhf.img analog@<pi-ip>:~/arm/

  # 1b. On the Pi — create the sysroot
  cd ~/arm
  sudo ./create_sysroot_armhf.sh extract_sysroot
  sudo ./create_sysroot_armhf.sh configure_sysroot
  sudo ./create_sysroot_armhf.sh fix_relativelinks

  # Package it
  cd staging
  sudo tar -czf ../sysroot-armhf.tar.gz sysroot

  # 1c. On the host — copy the tarball back and verify it
  cd ~/claude/scopy/ci/arm
  rsync -av analog@<pi-ip>:~/arm/sysroot-armhf.tar.gz docker/tarballs/
  ./verify_sysroot.sh

  This produces: ci/arm/docker/tarballs/sysroot-armhf.tar.gz (~1.7GB)

  Last resort (no armhf hardware): run the same three create_sysroot_armhf.sh steps on x86_64 inside a
  privileged ubuntu:24.04 container with qemu-user-static installed, after registering binfmt with
  `docker run --rm --privileged multiarch/qemu-user-static --reset -p yes`. The emulated chroot is much slower.


  ---
  Stage 2 — Build Qt6 host + cross tarballs (in Docker)
  
  This builds Qt6 twice: once for x86_64 (host tools: moc, rcc, uic), once cross-compiled for armhf.
  Runs inside a Docker container to guarantee all host dependencies are captured.
  Uses Dockerfile.qt6-build which has: ubuntu:24.04 + host build tools + sysroot from Stage 1.
  The Qt version comes from ci/versions.sh.

  # 2a. Build the Qt6 build image (versions.sh must be in the build context)
  cd ~/claude/scopy/ci/arm
  cp ../versions.sh .

  docker build \
      --progress plain \
      --tag scopy-qt6-build:latest \
      -f docker/Dockerfile.qt6-build \
      .

  # 2b. Clean any leftover staging from previous host runs (ownership conflicts, or an older Qt source)
  sudo rm -rf ci/arm/staging/qt-everywhere-src ci/arm/staging/build-qt6-host ci/arm/staging/build-qt6-armhf

  # 2c. Start an interactive container with the full scopy repo mounted
  cd ~/claude/scopy

  docker run -it --rm \
      -v $(pwd):/home/runner/scopy \
      -w /home/runner/scopy/ci/arm \
      scopy-qt6-build:latest \
      bash

  # 2d. Inside the container, run each step one by one:

  export SYSROOT=/opt/sysroot/armhf

  # Download Qt6 source (~1GB)
  ./build_qt6_armhf_cross.sh download

  # Build host tools — moc, rcc, uic (x86_64)
  ./build_qt6_armhf_cross.sh build_host

  # Configure cross-build (armhf)
  ./build_qt6_armhf_cross.sh configure

  # Build cross (armhf)
  ./build_qt6_armhf_cross.sh build

  # Install to /opt/Qt/<QT_VERSION>/armhf
  ./build_qt6_armhf_cross.sh install

  # Package tarballs (written to ci/arm/ via the mount)
  ./build_qt6_armhf_cross.sh package

  # Exit the container
  exit

  # 2e. Back on host — copy tarballs into the Docker tarballs directory
  cd ~/claude/scopy/ci/arm
  cp qt6-host-installed.tar.gz docker/tarballs/
  cp qt6-armhf-cross-installed.tar.gz docker/tarballs/

  This produces:
  - ci/arm/qt6-host-installed.tar.gz (~80MB) — x86_64 host tools
  - ci/arm/qt6-armhf-cross-installed.tar.gz (~53MB) — armhf cross libraries

  ---
  Stage 3 — Build the Docker image

  This takes the 3 tarballs and builds all Scopy third-party deps (libiio, qwt, etc.) inside the container.
  create_docker_image_qt6.sh copies versions.sh into the build context and uses local tarballs when present.

  cd ~/claude/scopy/ci/arm
  ./create_docker_image_qt6.sh armhf_cross

  The Dockerfile copies arm_cross_build_process.sh, versions.sh, cmake_toolchain_armhf.cmake, and copy-deps.sh into the image,
  then runs clone and build_deps which cross-compiles the third-party libraries.

  ---
  Stage 4 — Build Scopy + AppImage using the Docker image

  cd ~/claude/scopy

  docker run --rm \
      -v $(pwd):/home/runner/scopy \
      -w /home/runner/scopy \
      docker.cloudsmith.io/adi/scopy-dockers/scopy2-armhf-cross-qt6:testing \
      bash -c "./ci/arm/arm_cross_build_process.sh download_cmake generate_appimage"

  This produces: Scopy-armhf.AppImage in the repo root.
