#!/bin/bash -ex

# Create Docker Image for the Android (Qt6) APK Build
# ===================================================
# Usage: ./create_docker_image.sh android_qt6
#        docker push docker.cloudsmith.io/adi/scopy-dockers/scopy2-android-qt6:testing
#
# Tags the image as :testing (ci_* branches) by default; TAG=latest promotes it.

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

TAG=${TAG:-testing}
IMAGE_BASE=docker.cloudsmith.io/adi/scopy-dockers

# The build context is this folder, so bring in the shared versions for the image build.
# The copy is git-ignored and removed on exit, also when the build fails.
cp $SRC_SCRIPT/../versions.sh $SRC_SCRIPT/versions.sh
trap 'rm -f "$SRC_SCRIPT/versions.sh"' EXIT

android(){
	# Context is ci/android so the Dockerfile can COPY android_toolchain.sh and
	# android_deps_build.sh. Single ABI (arm64-v8a), set by ENV in the Dockerfile.
	pushd $SRC_SCRIPT
	docker build \
		-t $IMAGE_BASE/scopy2-android-qt6:$TAG \
		--build-arg BASE_IMAGE=ubuntu:24.04 \
		-f docker/Dockerfile .
	popd
}

android_qt6(){ android; }

for arg in $@; do
	$arg
done
