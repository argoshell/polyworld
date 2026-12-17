// Runs the Polyworld simulation (WebAssembly) off the main thread and posts
// world snapshots to the page.
//
// Messages in:  { type: 'start', worldfile }
//                 overrides: 'Key=Value\n...' (optional)
//               { type: 'play' } | { type: 'pause' } | { type: 'step' }
//               { type: 'rate', stepsPerSecond }     (0 = as fast as possible)
//               { type: 'select', number }           (agent whose retina to send; -1 = none)
// Messages out: { type: 'ready' }
//               { type: 'snapshot', data: Float32Array, retina: Uint8Array|null,
//                 stepsPerSecond, ended }
//               { type: 'error', message }

import createPolyworld from './build/polyworld.mjs';

let pw = null;
let playing = false;
let rate = 30;
let selected = -1;
let ended = false;
let owed = 0;
let lastTick = 0;
let recentSteps = [];   // [time, steps] for a steps/s estimate

const FRAME_MS = 1000 / 30;      // how often to send snapshots
const BUDGET_MS = 25;            // max time per tick spent stepping

function snapshot() {
  const ptr = pw._pw_snapshot();
  const len = pw._pw_snapshot_len();
  const data = pw.HEAPF32.slice(ptr >> 2, (ptr >> 2) + len);

  let retina = null;
  if (selected >= 0) {
    const width = pw._pw_retina(selected);
    if (width > 0) {
      const p = pw._pw_retina_buffer();
      retina = pw.HEAPU8.slice(p, p + width * 4);
    }
  }

  const now = performance.now();
  recentSteps = recentSteps.filter(([t]) => now - t < 2000);
  const steps = recentSteps.reduce((sum, [, n]) => sum + n, 0);
  const span = recentSteps.length ? (now - recentSteps[0][0]) / 1000 : 0;

  const msg = { type: 'snapshot', data, retina, stepsPerSecond: span > 0.25 ? steps / span : 0, ended };
  postMessage(msg, [data.buffer].concat(retina ? [retina.buffer] : []));
}

function runSteps(n) {
  const t0 = performance.now();
  let taken = 0;
  while (taken < n && performance.now() - t0 < BUDGET_MS) {
    const k = pw._pw_step(1);
    if (k === 0) break;
    taken += k;
  }
  if (taken) recentSteps.push([performance.now(), taken]);
  ended = pw._pw_ended() === 1;
  if (ended) playing = false;
  return taken;
}

function tick() {
  const now = performance.now();
  const dt = (now - lastTick) / 1000;
  lastTick = now;

  if (playing) {
    if (rate === 0) {
      runSteps(Infinity);
    } else {
      owed = Math.min(owed + rate * dt, rate);   // don't build up a backlog
      const n = Math.floor(owed);
      owed -= runSteps(n);
    }
  }
  snapshot();
  setTimeout(tick, Math.max(0, FRAME_MS - (performance.now() - now)));
}

onmessage = async (e) => {
  const msg = e.data;
  try {
    switch (msg.type) {
      case 'start': {
        pw = await createPolyworld({
          print: (s) => console.log('[polyworld]', s),
          printErr: (s) => console.warn('[polyworld]', s),
        });
        pw.ccall('pw_init', 'number', ['string', 'string'], [msg.worldfile, msg.overrides || '']);
        postMessage({ type: 'ready' });
        lastTick = performance.now();
        tick();
        break;
      }
      case 'play': if (!ended) { playing = true; owed = 0; } break;
      case 'pause': playing = false; break;
      case 'step': if (!ended) runSteps(1); break;
      case 'rate': rate = msg.stepsPerSecond; owed = 0; break;
      case 'select': selected = msg.number; break;
    }
  } catch (err) {
    postMessage({ type: 'error', message: String(err && err.message || err) });
  }
};
