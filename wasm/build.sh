#!/bin/bash
# One-command build and run of the WebAssembly simulation core, via Docker.
#
#   wasm/build.sh                       # build (Node + browser)
#   PW_EXTRA_WORLDFILES="a.wf b.wf" wasm/build.sh   # also support these
#                                       # worldfiles' dyn properties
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

# 1. GSL, then a Node build (with whatever dyn-property variants exist).
docker_run 'bash wasm/deps.sh && emmake make -f wasm/Makefile -j$(nproc)'
# 2. Collect the C++ each built-in world generates (plus PW_EXTRA_WORLDFILES).
docker_run "bash wasm/gen_variants.sh ${PW_EXTRA_WORLDFILES:-}"
# 3. Rebuild both versions with those variants compiled in.
docker_run 'emmake make -f wasm/Makefile all web -j$(nproc)'
echo "Built wasm/out/polyworld.js (Node) and wasm/web/build/ (browser)"
