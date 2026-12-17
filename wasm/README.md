# Polyworld in WebAssembly

This folder builds the Polyworld simulation core (`src/library`) to
WebAssembly with Emscripten. It runs in the browser (`wasm/web/`) and
headless under Node.

## Build and run

Needs only Docker.

```
bash wasm/build.sh
bash wasm/build.sh run worldfiles/hello.wf --steps 500 --every 100
```

Then serve `wasm/web/` with any static web server and open it, for example:

```
python -m http.server 8642 --directory wasm/web
```

It is published to GitHub Pages by `.github/workflows/pages.yml` on every
push to the `wasm` branch.

The page runs the simulation in a Web Worker (`wasm/web/sim-worker.js`) and
draws it with Three.js (`wasm/web/main.js`, loaded from a CDN). Click an agent
to see its retina, the one-row image its visual neurons get each step, and to
follow it.

For the Node build, `--steps N` limits the run, `--every N` prints a status line every N steps,
`--retina-stats 1` prints the colours agents are seeing at the end, and any
other `--Key value` overrides a worldfile property, as in desktop Polyworld.

## What differs from desktop Polyworld

| Desktop | WebAssembly build |
|---|---|
| Agent vision renders each agent's view with OpenGL and reads one pixel row back (`QtAgentPovRenderer`) | `wasm/src/CpuAgentPovRenderer.cc` computes that row on the CPU: one ray per retina pixel through the pixel centre, nearest surface, flat colour. It reproduces the GL path's camera, geometry, colours and depth test. |
| Worldfile expressions are evaluated by a `python` subprocess (`proplib/interpreter.py`) | `src/library/proplib/pyexpr.cc`, a C++ evaluator for the Python subset expressions use. Matches Python 3 on `wasm/test/pyexpr_cases.txt`. |
| C++ generated from the worldfile (`run/.cppprops/generated.cc`) is compiled with `make` and `dlopen`ed at startup | The generated file is compiled into the module. At startup the simulator regenerates it and checks it matches; if you switch to a worldfile that generates different code, it says so: copy `run/.cppprops/generated.cc` to `wasm/out/cppprops/generated.cc` and rebuild. |
| `system()` for `mkdir -p`, `cp`, etc. | A small built-in stand-in (`pw_system` in `utils/misc.cc`). |
| Qt UI, OpenGL scene views and movie recording | Not built: OpenGL calls are no-ops (`wasm/src/gl_null.cc`) and scene renderers render nothing. |

Vision notes:

- The CPU renderer ignores the 1-pixel line drawn along each barrier's top edge.
- Fog (off by default) is applied as the worldfile specifies. In the Qt build
  the fog setting most likely never reached the vision GL context.
- `PW_VERIFY_VISION=1` renders every retina a second time without culling or
  early exit and reports any pixel that differs. 0 of 1.69M pixels differed
  over 300 steps of `hello.wf`.

## Performance

`hello.wf` (about 280 agents) in Node 22: around 85–100 steps/s at peak
population and 260 steps/s at about 100 agents. Runs are deterministic.
