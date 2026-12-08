#!/bin/bash -ex

# Create Docker Image for Ubuntu Build (Qt6)
# ===========================
# Usage: ./create_docker_image.sh ubuntu22 ubuntu24 ubuntu26
#        TAG=latest ./create_docker_image.sh ubuntu24
#
# TAG defaults to "testing", the staging tag a freshly built image lands on. It is an environment
# variable rather than $1 because $1 is the target function name consumed by the dispatch loop at
# the bottom - same convention as ci/arm/create_docker_image_qt6.sh. main builds against :latest.

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )

TAG=${TAG:-testing}
IMAGE_BASE=docker.cloudsmith.io/adi/scopy-dockers

# The build context is this folder, so bring in the shared versions for the image build.
# The copy is git-ignored and removed on exit, also when the build fails.
cp $SRC_SCRIPT/../versions.sh $SRC_SCRIPT/versions.sh
trap 'rm -f "$SRC_SCRIPT/versions.sh"' EXIT

ubuntu22(){
	pushd $SRC_SCRIPT
	docker build \
		-t $IMAGE_BASE/scopy2-ubuntu22-qt6:$TAG \
		--build-arg BASE_IMAGE=ubuntu:22.04 \
		-f docker_ubuntu/Dockerfile .
	popd
}

ubuntu24(){
	pushd $SRC_SCRIPT
	docker build \
		-t $IMAGE_BASE/scopy2-ubuntu24-qt6:$TAG \
		--build-arg BASE_IMAGE=ubuntu:24.04 \
		-f docker_ubuntu/Dockerfile .
	popd
}

ubuntu26(){
	pushd $SRC_SCRIPT
	docker build \
		-t $IMAGE_BASE/scopy2-ubuntu26-qt6:$TAG \
		--build-arg BASE_IMAGE=ubuntu:26.04 \
		-f docker_ubuntu/Dockerfile .
	popd
}

ubuntu22_qt6(){ ubuntu22; }
ubuntu24_qt6(){ ubuntu24; }
ubuntu26_qt6(){ ubuntu26; }

for arg in $@; do
	$arg
done
