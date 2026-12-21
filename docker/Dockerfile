# Build environment (image osdboot-env): mipsel binutils, python, the i386 runtime
# the Sony compilers need and the pinned clang-format. The compilers themselves are
# not baked in: make toolchain puts them in docker/toolchain/.
FROM debian:bookworm@sha256:9344f8b8992482f80cba753f323adeaf17690076c095ccff6cc9536be98185dc

RUN dpkg --add-architecture i386 && apt-get update && apt-get install -y --no-install-recommends \
    binutils-mipsel-linux-gnu make libc6:i386 python3 python3-pip \
    && rm -rf /var/lib/apt/lists/*

# The version tools/format.py pins.
ARG CLANG_FORMAT_VERSION=23.1.5
RUN pip3 install --no-cache-dir --break-system-packages clang-format==${CLANG_FORMAT_VERSION}

WORKDIR /work
