#!/bin/bash
# Collect the C++ that proplib generates for each built-in world (plus any
# worldfiles given as arguments) into wasm/out/cppprops/variants/, one file
# per distinct text. Needs a Node build (wasm/out/polyworld.js) to exist;
# rebuild afterwards to compile the variants in.
# Run inside the emscripten/emsdk container from the repo root.
set -euo pipefail

VARIANTS=wasm/out/cppprops/variants
mkdir -p "$VARIANTS"
rm -f "$VARIANTS"/*.cc   # start fresh so edited worlds leave no stale variants

for wf in $(python3 wasm/stage_worlds.py sources) "$@"; do
    rm -rf run
    # Generation happens before the compiled-in check, so this works even
    # when the variant isn't in the build yet (the run then stops with an error).
    node wasm/out/polyworld.js --steps 0 "$wf" > /dev/null 2>&1 || true
    if [ ! -f run/.cppprops/generated.cc ]; then
        echo "gen_variants: $wf did not generate C++ (does it load?)" >&2
        node wasm/out/polyworld.js --steps 0 "$wf" 2>&1 | tail -5 >&2
        exit 1
    fi
    sum=$(md5sum < run/.cppprops/generated.cc | cut -c1-12)
    cp run/.cppprops/generated.cc "$VARIANTS/$sum.cc"
    echo "  $wf -> $sum"
done
rm -rf run
