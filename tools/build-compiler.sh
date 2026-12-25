#!/bin/bash
# build-compiler.sh : build peppc, the PowerPC NT compiler (static binaries), in an Ubuntu 22.04 container -> ext/peppc-build/toolchain
R=$(cd "$(dirname "$0")/../ext" && pwd); mkdir -p "$R/peppc-build/gcc-build"
podman run --rm --security-opt label=disable -v "$R:/x" docker.io/library/ubuntu:22.04 bash -c 'set -e
apt-get -qq update; apt-get -qq install -y build-essential flex bison texinfo libgmp-dev libmpfr-dev libmpc-dev zlib1g-dev >/dev/null
cd /x/peppc-build/gcc-build; CFLAGS="-O2 -w" CXXFLAGS="-O2 -w" LDFLAGS=-static ../../peppc/configure --target=powerpcle-pe-winnt --prefix=/x/peppc-build/toolchain --enable-languages=c --disable-libssp --disable-lto --disable-plugin --disable-nls --disable-werror --src=../../peppc MAKEINFO=missing >conf.log 2>&1
nice make -j$(nproc) all-gcc >make.log 2>&1; cd gcc; make -k install >inst.log 2>&1 || true; ls -la /x/peppc-build/toolchain/bin'
