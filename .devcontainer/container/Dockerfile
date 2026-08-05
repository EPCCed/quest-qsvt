
# syntax=docker/dockerfile:1

# -----------------------------------------------------------------------------
# Shared development environment
# -----------------------------------------------------------------------------
FROM fedora:44 AS base

LABEL authors="Erich Essmann"

RUN dnf -y upgrade --refresh \
    && dnf -y group install \
        rpm-development-tools \
        c-development \
        development-tools \
    && dnf -y install \
        git \
        git-lfs \
        cmake \
        ninja-build \
        zsh \
        llvm \
        llvm-devel \
        clang \
        clang-devel \
        spdlog-devel \
        boost-devel \
        hdf5-devel \
        hdf5-openmpi-devel \
        numactl-devel \
    && dnf clean all \
    && rm -rf /var/cache/dnf

RUN groupadd clion \
    && useradd \
        --create-home \
        --gid clion \
        --shell /usr/bin/zsh \
        clion \
    && install -d \
        --owner=clion \
        --group=clion \
        /opt

ENV VCPKG_ROOT=/opt/vcpkg

USER clion
WORKDIR /home/clion

RUN git lfs install


# -----------------------------------------------------------------------------
# Shared QuEST source
# -----------------------------------------------------------------------------
FROM base AS quest-source

ARG QUEST_REF=devel

RUN git clone \
        --branch "${QUEST_REF}" \
        --single-branch \
        https://github.com/QuEST-Kit/QuEST.git \
        /tmp/QuEST


# -----------------------------------------------------------------------------
# Shared vcpkg source
# -----------------------------------------------------------------------------
FROM base AS vcpkg-source

RUN git clone \
        https://github.com/microsoft/vcpkg.git \
        /tmp/vcpkg


# =============================================================================
# CPU variant
# =============================================================================

# -----------------------------------------------------------------------------
# Build QuEST without CUDA
# -----------------------------------------------------------------------------
FROM base AS quest-cpu-build

COPY --from=quest-source \
    --chown=clion:clion \
    /tmp/QuEST \
    /tmp/QuEST

WORKDIR /tmp

RUN mkdir -p /tmp/QuEST/build \
    && cd /tmp/QuEST/build \
    && cmake \
        -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/opt/ \
        -DCMAKE_C_COMPILER=gcc \
        -DCMAKE_CXX_COMPILER=g++ \
        .. \
    && ninja install


# -----------------------------------------------------------------------------
# Final CPU development image
# -----------------------------------------------------------------------------
FROM base AS cpu

COPY --from=quest-cpu-build \
    --chown=clion:clion \
    /opt/ \
    /opt/

COPY --from=vcpkg-source \
    --chown=clion:clion \
    /tmp/vcpkg/ \
    /opt/vcpkg/

WORKDIR /home/clion


# =============================================================================
# CUDA variant
# =============================================================================

# -----------------------------------------------------------------------------
# Shared CUDA development environment
# -----------------------------------------------------------------------------
FROM base AS cuda-base

USER root

RUN dnf -y install \
        dnf5-plugins \
        gcc15 \
        gcc15-c++ \
    && dnf config-manager addrepo \
        --from-repofile="https://developer.download.nvidia.com/compute/cuda/repos/fedora44/x86_64/cuda-fedora44.repo" \
    && dnf -y install cuda-toolkit-13-3 \
    && dnf clean all \
    && rm -rf /var/cache/dnf

ENV CUDA_HOME=/usr/local/cuda-13.3
ENV PATH="${CUDA_HOME}/bin:${PATH}"
ENV LD_LIBRARY_PATH="${CUDA_HOME}/lib64"

USER clion
WORKDIR /home/clion


# -----------------------------------------------------------------------------
# Build QuEST with CUDA
# -----------------------------------------------------------------------------
FROM cuda-base AS quest-cuda-build

COPY --from=quest-source \
    --chown=clion:clion \
    /tmp/QuEST \
    /tmp/QuEST

WORKDIR /tmp

RUN mkdir -p /tmp/QuEST/build \
    && cd /tmp/QuEST/build \
    && cmake \
        -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DQUEST_ENABLE_CUDA=ON \
        -DQUEST_ENABLE_BMI2=ON \
        -DCMAKE_CUDA_ARCHITECTURES=89 \
        -DCMAKE_INSTALL_PREFIX=/opt/ \
        -DCMAKE_C_COMPILER=gcc-15 \
        -DCMAKE_CXX_COMPILER=g++-15 \
        .. \
    && ninja install


# -----------------------------------------------------------------------------
# Final CUDA development image
# -----------------------------------------------------------------------------
FROM cuda-base AS cuda

COPY --from=quest-cuda-build \
    --chown=clion:clion \
    /opt/ \
    /opt/

COPY --from=vcpkg-source \
    --chown=clion:clion \
    /tmp/vcpkg/ \
    /opt/vcpkg/

WORKDIR /home/clion