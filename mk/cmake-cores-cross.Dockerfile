# The image mk/build-ppsspp.sh builds a core in on a host that is not arm64:
# the same Debian bullseye snapshot as mk/cmake-cores.Dockerfile, so the same
# GCC 10.2 and the same glibc and libstdc++ to ask the device for, but its
# aarch64 cross compiler on the host's own CPU instead of the native one under
# QEMU. The arm64 libraries PPSSPP's OpenGL ES build links (libGLESv2, libEGL,
# zlib) come from the same snapshot through multiarch.
#
#   docker build -f mk/cmake-cores-cross.Dockerfile -t zyperos-cmake-cores-cross mk
FROM debian:bullseye-slim

ARG DEBIAN_SNAPSHOT=20260901T000000Z
RUN printf '%s\n' \
        "deb http://snapshot.debian.org/archive/debian/${DEBIAN_SNAPSHOT} bullseye main" \
        "deb http://snapshot.debian.org/archive/debian-security/${DEBIAN_SNAPSHOT} bullseye-security main" \
        "deb http://snapshot.debian.org/archive/debian/${DEBIAN_SNAPSHOT} bullseye-updates main" \
        > /etc/apt/sources.list \
    && dpkg --add-architecture arm64

# Retries, as mk/cmake-cores.Dockerfile has them: snapshot.debian.org answers
# 503 and 504 under load.
RUN apt-get -o Acquire::Check-Valid-Until=false -o Acquire::Retries=10 update \
    && for try in 1 2 3 4 5 6 7 8; do \
           apt-get -o Acquire::Retries=10 install -y --no-install-recommends \
               g++-aarch64-linux-gnu binutils-aarch64-linux-gnu make cmake pkg-config \
               libgles-dev:arm64 libegl-dev:arm64 zlib1g-dev:arm64 python3 && break; \
           [ $try = 8 ] && exit 1; sleep 10; \
       done \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
