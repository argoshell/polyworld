#!/bin/bash
# Builds third-party dependencies (GSL) for WebAssembly.
# Run inside the emscripten/emsdk container with the repo mounted at /src:
#   docker run --rm -v <repo>:/src -w /src emscripten/emsdk bash wasm/deps.sh
set -euo pipefail

GSL_VERSION=2.8
GSL_SHA256=69614b7005133a2d3a75827044164de98670568382e3192888a3185578451a70
DEPS=/src/wasm/.deps
PREFIX=$DEPS/prefix

mkdir -p "$DEPS"
cd "$DEPS"

if [ -f "$PREFIX/lib/libgsl.a" ]; then
    echo "GSL already built at $PREFIX"
    exit 0
fi

if [ ! -d "gsl-$GSL_VERSION" ]; then
    # Debian's copy of the upstream source (ftp.gnu.org is often unreachable).
    if [ ! -f gsl.tar.gz ]; then
        curl -fsSL -o gsl.tar.gz "https://deb.debian.org/debian/pool/main/g/gsl/gsl_${GSL_VERSION}+dfsg.orig.tar.gz"
    fi
    echo "$GSL_SHA256  gsl.tar.gz" | sha256sum -c -
    tar xzf gsl.tar.gz
fi

cd "gsl-$GSL_VERSION"
emconfigure ./configure --prefix="$PREFIX" --disable-shared --enable-static CFLAGS="-O2"
# Debian's tarball strips the docs, so drop doc/ from the build.
sed -i -E 's/^(SUBDIRS = .*) doc( |$)/\1\2/' Makefile
emmake make -j"$(nproc)"
emmake make install
echo "GSL built at $PREFIX"
