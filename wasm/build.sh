#!/bin/bash
# One-command build and run of the WebAssembly simulation core, via Docker.
#
#   wasm/build.sh                       # build (Node + browser)
#   wasm/build.sh run worldfiles/hello.wf [--steps N] [--every N]
#
# Needs only Docker. Uses the official emscripten/emsdk image.
set -euo pipefail
cd "$(dirname "$0")/.."
REPO="$(pwd -W 2>/dev/null || pwd)"   # Windows path under Git Bash
IMAGE=emscripten/emsdk
docker_run() { MSYS_NO_PATHCONV=1 docker run --rm -v "$REPO:/src" -w /src -e PW_VERIFY_VISION "$IMAGE" bash -c "$1"; }

if [ "${1:-}" = "run" ]; then
    shift
    WF="$1"; shift
    docker_run "rm -rf run && node wasm/out/polyworld.js $* $WF"
    exit
fi

docker_run 'bash wasm/deps.sh && emmake make -f wasm/Makefile -j$(nproc)'

# The C++ that proplib generates from a worldfile must be compiled in.
# Generate it for hello.wf if none is present yet, then rebuild.
if [ ! -f wasm/out/cppprops/generated.cc ]; then
    docker_run 'rm -rf run; node wasm/out/polyworld.js --steps 0 worldfiles/hello.wf >/dev/null 2>&1 || true'
    mkdir -p wasm/out/cppprops
    cp run/.cppprops/generated.cc wasm/out/cppprops/generated.cc
    docker_run 'emmake make -f wasm/Makefile -j$(nproc)'
fi
docker_run 'emmake make -f wasm/Makefile web -j$(nproc)'
echo "Built wasm/out/polyworld.js (Node) and wasm/web/build/polyworld.mjs (browser)"
