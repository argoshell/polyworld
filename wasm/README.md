# Polyworld in WebAssembly

This folder builds the Polyworld simulation core (`src/library`) to
WebAssembly with Emscripten. It runs in the browser (`wasm/web/`) and
headless under Node.

Live: https://argoshell.github.io/polyworld/ (published by
`.github/workflows/pages.yml` on every push to the `wasm` branch).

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

For the Node build, `--steps N` limits the run, `--every N` prints a status
line every N steps, `--retina-stats 1` prints the colours agents are seeing
at the end, and any other `--Key value` overrides a worldfile property, as in
desktop Polyworld. `PW_DUMP_BARRIERS=1` prints barrier positions at the start
and end.

## The browser version

The page runs the simulation in a Web Worker (`wasm/web/sim-worker.js`) and
draws it with Three.js (`wasm/web/main.js`, loaded from a CDN).

- **World**: pick one of the built-in worlds (below).
- **Settings**: world size, edges, population and food limits, food growth,
  whether dead agents become food, when to stop, and the random seed. The
  form shows the values the simulator actually resolved (defaults,
  expressions and overrides included); changed settings are highlighted and
  applied as overrides when the world restarts. The simulator validates them
  and any error is shown with the rule it broke.
- **Edit worldfile**: the full text of the world's worldfile. Edits are kept
  in the browser (localStorage) until you revert them; you can also open a
  `.wf` file from disk or download the edited text.
- **Link**: the address holds the world and your changed settings
  (`#world=small&MaxAgents=80`), so a link reproduces a run. Any worldfile
  property can be set this way, not only those in the form.
- Click an agent to see its retina, the one-row image its visual neurons get
  each step, and to follow it.

### Built-in worlds

Listed in `wasm/worlds/worlds.json`, with a name, a summary, and overrides
applied on top of the worldfile (all of them set `MaxSteps 0`, to run until
stopped).

| World | Worldfile | Notes |
|---|---|---|
| Hello world | `worldfiles/hello.wf` | Polyworld's defaults. |
| Small world | `wasm/worlds/small.wf` | 40×40, up to 60 agents, no walls. |
| Wraparound | `wasm/worlds/wraparound.wf` | No walls, `Edges W`. |
| Food patches | `wasm/worlds/patches.wf` | Food only in two round patches. |
| Poison | `wasm/worlds/poison.wf` | Nutritious and poisonous food. A port of `worldfiles/legacy/poison.wf` (see below). |
| Growing barriers | `worldfiles/m-neurons/growingBarriers.wf` | Uses dyn properties. |
| Growing barriers, with bricks | `worldfiles/m-neurons/growingBarriers_grayBricks.wf` | Uses dyn properties. |
| Feed the young | `worldfiles/social/feed_young.wf` | Uses dyn properties; `RecordContacts False` keeps its log from growing in memory. |

### Adding a worldfile

1. Add an entry to `wasm/worlds/worlds.json` (`id`, `name`, `source`,
   `summary`, `overrides`). Browser-only worldfiles go in `wasm/worlds/`.
2. Run `bash wasm/build.sh`. It collects the C++ that each world generates
   (`wasm/gen_variants.sh`) and compiles all of them in.

A worldfile whose properties are all ordinary values or Python-style
expressions needs no new code: it generates the same C++ as `hello.wf`. Only
`dyn` properties, which are C++ that Polyworld compiles at startup, need
step 2. To run such a worldfile under Node without listing it for the
browser, use `PW_EXTRA_WORLDFILES="path/to/world.wf" bash wasm/build.sh`.

## What differs from desktop Polyworld

| Desktop | WebAssembly build |
|---|---|
| Agent vision renders each agent's view with OpenGL and reads one pixel row back (`QtAgentPovRenderer`) | `wasm/src/CpuAgentPovRenderer.cc` computes that row on the CPU: one ray per retina pixel through the pixel centre, nearest surface, flat colour. It reproduces the GL path's camera, geometry, colours and depth test. |
| Worldfile expressions are evaluated by a `python` subprocess (`proplib/interpreter.py`) | `src/library/proplib/pyexpr.cc`, a C++ evaluator for the Python subset expressions use. Matches Python 3 on `wasm/test/pyexpr_cases.txt`. |
| C++ generated from the worldfile's dyn properties (`run/.cppprops/generated.cc`) is compiled with `make` and `dlopen`ed at startup | Each built-in world's generated C++ is compiled in ahead of time (`wasm/cppprops_variants.py` renames each variant's symbols and writes a table). At startup the simulator regenerates the code as usual and runs the compiled-in variant with the same text. A worldfile whose dyn code isn't built in stops with an explanation. |
| `system()` for `mkdir -p`, `cp`, etc. | A small built-in stand-in (`pw_system` in `utils/misc.cc`). |
| Qt UI, OpenGL scene views and movie recording | Not built: OpenGL calls are no-ops (`wasm/src/gl_null.cc`) and scene renderers render nothing. |

### Old worldfiles

`worldfiles/legacy/` holds worldfiles in two older formats. Neither runs here,
and neither runs in current desktop Polyworld, because the same converter
(`proplib/convert.cc`) is used:

- The oldest format (values before names, starting with a version number,
  like `28 version`) has no converter: Polyworld treats it as version 1, and
  the converted text doesn't parse ("Unexpected '28'").
- Version 1 (`Name value` without `@version 2`) is converted automatically,
  but `poison.wf` fails on a negative number in an array, and
  `dynfood_coupling.wf` on a property with several conditions ("Cannot auto
  convert multiple conditions"). `poison.wf` is ported by hand as
  `wasm/worlds/poison.wf`.

### Vision notes

- The CPU renderer ignores the 1-pixel line drawn along each barrier's top edge.
- Fog (off by default) is applied as the worldfile specifies. In the Qt build
  the fog setting most likely never reached the vision GL context.
- `PW_VERIFY_VISION=1` renders every retina a second time without culling or
  early exit and reports any pixel that differs. None differed over 150
  steps of `hello.wf` (0.9M pixels).

## Browser API

`wasm/web_src/web_api.cc` exports `pw_init(worldfile, overrides)`,
`pw_step(n)`, `pw_snapshot()` (the visible world packed as floats; layout in
the source), `pw_retina(agentNumber)` and `pw_property(name)` (a resolved
top-level setting). The schema and object meshes are embedded in the
module's virtual filesystem; the page writes the worldfile there, and the
logs the simulator writes stay in memory.

## Performance

`hello.wf` (about 280 agents) under Node: around 85–100 steps/s at peak
population and 260 steps/s at about 100 agents; Small world runs at 400–650
steps/s. In the browser, at "Max", expect somewhat less. Runs are
deterministic: the same worldfile, settings and seed give the same run.

## License

Polyworld is distributed under the Apple Public Source License 2.0
(`LICENSE.txt`), and so is this port. As section 2.2 requires, each
Polyworld source file changed here carries the License's Exhibit A notice
and a note of what changed and when; new C++ files that build on Polyworld
carry the notice too. The published site includes `LICENSE.txt`, and the
page, the JavaScript module and the WebAssembly binary state where the source
is available (section 2.3).
