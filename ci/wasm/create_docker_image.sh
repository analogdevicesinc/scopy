#!/bin/bash -ex

# Create Docker Image for the WebAssembly Build (Qt6)
# ===========================
# Usage: ./create_docker_image.sh wasm
#        TAG=latest ./create_docker_image.sh wasm
#
# TAG defaults to "testing". It is an environment variable rather than $1 because $1 is the target
# function name consumed by the dispatch loop at the bottom - same convention as
# ci/ubuntu/create_docker_image.sh.

SRC_SCRIPT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )
SRC_DIR=$( cd -- "$SRC_SCRIPT" &> /dev/null && cd ../../ && pwd )

TAG=${TAG:-testing}

wasm(){
	pushd $SRC_DIR
	docker build \
		-t scopy2-wasm-qt6:$TAG \
		--build-arg BASE_IMAGE=ubuntu:24.04 \
		-f ci/wasm/docker/Dockerfile .
	popd
}

wasm_qt6(){ wasm; }

for arg in $@; do
	$arg
done
