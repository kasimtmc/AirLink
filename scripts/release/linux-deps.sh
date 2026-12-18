#!/usr/bin/env bash
# The packages a Linux release build needs on Ubuntu 22.04 (the CI runner, or a container of it):
# the oldest Ubuntu LTS still supported, so the build runs on glibc 2.35 and newer (the AppImage
# catalog tests there). Ubuntu 22.04's own GCC is too old for Kompoz: GCC 14 comes from the
# toolchain PPA, and build-linux.sh links its C++ library in statically. PipeWire 0.3.48 is too old
# for the pipewire crate (screen sharing): its headers and client library come from the PipeWire
# upstream PPA (1.0, as Ubuntu 24.04 has). CMake 3.24+ from pip
# when the system's is older (22.04 has 3.22; the CI runner has a newer one already).
set -euo pipefail
sudo=""; [[ $(id -u) -ne 0 ]] && sudo=sudo
$sudo apt-get update
$sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends software-properties-common gpg-agent
$sudo add-apt-repository -y ppa:ubuntu-toolchain-r/test
$sudo add-apt-repository -y ppa:pipewire-debian/pipewire-upstream
$sudo apt-get update
$sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential g++-14 ninja-build pkg-config git curl ca-certificates file patchelf desktop-file-utils \
    libwayland-dev libxkbcommon-dev libx11-dev libxi-dev libxcursor-dev libxrandr-dev libvulkan-dev \
    libturbojpeg0-dev libwebp-dev libcurl4-openssl-dev libdbus-1-dev \
    libpipewire-0.3-dev libpulse-dev libssl-dev libclang-dev dpkg-dev fakeroot python3-pip
cmake_ok() {
    command -v cmake >/dev/null && printf '3.24\n%s\n' "$(cmake --version | sed -n 's/^cmake version //p')" | sort -VC
}
cmake_ok || { $sudo pip3 install --upgrade cmake; hash -r; cmake_ok; }
cmake --version | head -1
