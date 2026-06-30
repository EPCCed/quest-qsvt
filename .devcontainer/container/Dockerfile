FROM fedora:latest
LABEL authors="Erich Essmann"

RUN dnf update -y && \
    dnf group install -y rpm-development-tools system-tools admin-tools c-development development-tools && \
    dnf install -y git cmake ninja-build zsh llvm llvm-devel clang clang-devel spdlog-devel boost-devel \
    hdf5-devel hdf5-openmpi-devel git-lfs flang flang-devel openmpi-devel uv

RUN groupadd clion && useradd -g clion -p clion clion

RUN chsh -s /usr/bin/zsh clion

RUN chown -R clion:clion /opt

USER clion
ENV VCPKG_ROOT=/opt/vcpkg

RUN git lfs install

RUN pushd /opt && \
    git clone -b devel https://github.com/QuEST-Kit/QuEST.git && \
    mkdir -p QuEST/build && \
    pushd QuEST/build && \
    cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/ .. && \
    ninja install && \
    popd && \
    rm -rf QuEST && \
    git clone https://github.com/microsoft/vcpkg.git