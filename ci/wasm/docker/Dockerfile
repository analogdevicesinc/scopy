ARG BASE_IMAGE=ubuntu:24.04

FROM ${BASE_IMAGE}
SHELL ["/bin/bash", "-c"]

ARG USER=runner
ENV DEBIAN_FRONTEND=noninteractive
ENV CI_SCRIPT=ON

ENV TZ=Europe/Bucharest
RUN ln -snf /usr/share/zoneinfo/$TZ /etc/localtime && echo $TZ > /etc/timezone
RUN apt-get update && \
	apt-get -y upgrade && \
	apt-get install -y apt-utils sudo tzdata

RUN groupadd -g 1001 -r $USER && \
	useradd -u 1001 -g 1001 --create-home -r $USER

#Change password
RUN echo "$USER:$USER" | chpasswd

#Make sudo passwordless
RUN echo "${USER} ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/90-$USER && \
	usermod -aG sudo $USER

# Emscripten, Qt and the dependencies are built here, outside of the scripts folder that is removed afterwards
ENV STAGING_AREA=/opt/scopy-wasm
RUN mkdir -p $STAGING_AREA && chown $USER:$USER $STAGING_AREA

USER $USER
WORKDIR /home/${USER}/scripts
# the script finds the libiio patches next to itself
COPY ci/wasm/libiio-wasm-errno.patch ci/wasm/libiio-wasm-network.patch ci/wasm/wasm_build_process.sh ci/wasm/
# configure_system, one step per layer so that a failure doesn't repeat the steps that already worked
RUN ./ci/wasm/wasm_build_process.sh install_packages
RUN ./ci/wasm/wasm_build_process.sh install_emsdk
RUN ./ci/wasm/wasm_build_process.sh install_qt
RUN ./ci/wasm/wasm_build_process.sh build_qt
RUN ./ci/wasm/wasm_build_process.sh build_deps
WORKDIR /home/${USER}

# Clean image: the scripts and the Qt sources and build folder (the installed Qt stays)
RUN sudo rm -rf /home/${USER}/scripts $STAGING_AREA/qt-everywhere-src-* $STAGING_AREA/qt-build-wasm-jspi
RUN sudo rm -rf /var/lib/apt/lists/*

FROM scratch
COPY --from=0 / /
ENV CI_SCRIPT=ON
ENV STAGING_AREA=/opt/scopy-wasm
