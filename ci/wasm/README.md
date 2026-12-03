# WebAssembly build

Build the Docker image:

    ./ci/wasm/create_docker_image.sh wasm            

Build Scopy in the image (output in `build/`):

    docker run --rm --user root -e CI_SCRIPT=ON -v "$PWD":/src -w /src scopy2-wasm-qt6:testing bash -c \
        'git config --global --add safe.directory /src && /src/ci/wasm/wasm_build_process.sh build_scopy'

Serve it at http://localhost:8096/scopy.html:

    docker run --rm -p 8096:8096 --user root -v "$PWD":/src -w /src scopy2-wasm-qt6:testing \
        /src/ci/wasm/wasm_build_process.sh serve

`SCOPY_DEBUG_FLAGS=` (empty) builds without the debugging flags.
