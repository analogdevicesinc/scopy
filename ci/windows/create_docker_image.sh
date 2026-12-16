#!/bin/bash -ex

# Create Docker Image for Windows Build (MinGW, Qt6)
# ===========================
# Usage: ./create_docker_image.sh windows
#        TAG=latest ./create_docker_image.sh windows
#
# TAG defaults to "testing", the staging tag a freshly built image lands on; main builds against
# :latest. Same convention as ci/arm/create_docker_image_qt6.sh and ci/ubuntu/create_docker_image.sh.
#
# Requires Docker Desktop switched to WINDOWS CONTAINERS. The image is a servercore base with
# MSYS2 + MinGW64 inside, so it cannot be built from a Linux daemon. Locally, hyperv isolation
# and a generous memory cap are required - the dependency build is memory hungry.
#
# GitHub-hosted runners have no nested Hyper-V, so CI passes ISOLATION=process. That works on
# windows-2022 because the ltsc2022 base matches the host kernel. The memory cap is only passed
# with hyperv isolation.

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

TAG=${TAG:-testing}
ISOLATION=${ISOLATION:-hyperv}
# Note the image name has no scopy2- prefix, unlike every other image:
# .github/workflows/mingwbuild.yml pulls this exact name.
IMAGE=docker.cloudsmith.io/adi/scopy-dockers/scopy-windows-qt6

windows(){
	pushd $SRC_SCRIPT
	MEMORY_ARGS=()
	if [ "$ISOLATION" = "hyperv" ]; then
		MEMORY_ARGS=(--memory=16GB)
	fi
	docker build \
		-t $IMAGE:$TAG \
		--isolation=$ISOLATION \
		"${MEMORY_ARGS[@]}" \
		-f docker/Dockerfile .
	popd
}

windows_qt6(){ windows; }

for arg in $@; do
	$arg
done
