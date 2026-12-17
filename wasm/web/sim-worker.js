// Part of the Polyworld WebAssembly port (https://github.com/argoshell/polyworld).
// Licensed under the Apple Public Source License 2.0; see LICENSE.txt.
//
// Runs the Polyworld simulation (WebAssembly) off the main thread and posts
// world snapshots to the page. One worker runs one world: to change worlds,
// the page ends this worker and starts a new one.
//
// Messages in:  { type: 'start', name, text, overrides, properties }
//                 name:       file name to give the worldfile ('hello.wf')
//                 text:       the worldfile's contents
//                 overrides:  { Key: 'Value', ... }, like desktop --Key Value
//                 properties: names of settings to report back in 'ready'
//               { type: 'play' } | { type: 'pause' } | { type: 'step' }
//               { type: 'rate', stepsPerSecond }     (0 = as fast as possible)
//               { type: 'select', number }           (agent whose retina to send; -1 = none)
// Messages out: { type: 'ready', properties: { Key: 'value', ... } }
//               { type: 'snapshot', data: Float32Array, retina: Uint8Array|null,
//                 stepsPerSecond, ended }
//               { type: 'error', message, log }   (the simulation has stopped)

import createPolyworld from './build/polyworld.mjs';

let pw = null;
let playing = false;
let rate = 30;
let selected = -1;
let ended = false;
let failed = false;
let owed = 0;
let lastTick = 0;
let recentSteps = [];   // [time, steps] for a steps/s estimate
const log = [];         // the simulator's recent console output

const FRAME_MS = 1000 / 30;      // how often to send snapshots
const BUDGET_MS = 25;            // max time per tick spent stepping
const LOG_LINES = 200;

function record(line) {
  log.push(line);
  if (log.length > LOG_LINES) log.shift();
}

// The simulator reports a fatal error by printing it and calling exit(),
// which reaches us as an exception. Show the printed error, not the exception.
function fail(err) {
  failed = true;
  playing = false;
  let message = String((err && err.message) || err);
  if (err?.name === 'ExitStatus' || /ExitStatus|exit\(|Program terminated|unreachable|Aborted/.test(message)) {
    // The error is the last thing printed: from its first line to the end.
    let i = log.length - 1;
    while (i >= 0 && !/ERROR|not compiled|[Aa]ssertion|Aborted/.test(log[i])) i--;
    message = i >= 0 ? log.slice(i, i + 12).join('\n') : 'The simulation stopped with an error.';
  }
  const where = describeLocations(message);
  if (where) message += `\n\n${where}`;
  postMessage({ type: 'error', message, log: log.slice(-40).join('\n'), properties: readProperties() });
}

// Errors name places like "./etc/worldfile.wfs:126". Quote those lines (and
// the setting they belong to) so the message makes sense without the files.
function describeLocations(text) {
  const seen = new Set();
  const out = [];
  for (const [, path, num] of text.matchAll(/([\w./-]+\.wfs?(?:\.v2)?):(\d+)/g)) {
    const key = `${path}:${num}`;
    if (seen.has(key)) continue;
    seen.add(key);
    let lines;
    try {
      lines = pw.FS.readFile(path.replace(/^\.\//, '/'), { encoding: 'utf8' }).split('\n');
    } catch {
      continue;
    }
    const i = Number(num) - 1;
    const line = (lines[i] || '').trim();
    if (!line) continue;
    // In the schema, the setting is the nearest "Name {" above at the top level.
    let setting = '';
    if (path.endsWith('.wfs')) {
      for (let j = i; j >= 0; j--) {
        const m = /^([A-Za-z]\w*)\s*\{/.exec(lines[j]);
        if (m) { setting = m[1]; break; }
      }
    }
    const file = path.endsWith('.wfs') ? 'schema' : 'worldfile';
    out.push(`${setting ? `${setting}, ` : ''}${file} line ${num}: ${line}`);
  }
  return out.join('\n');
}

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
  if (failed) return;
  const now = performance.now();
  const dt = (now - lastTick) / 1000;
  lastTick = now;

  try {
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
  } catch (err) {
    fail(err);
    return;
  }
  setTimeout(tick, Math.max(0, FRAME_MS - (performance.now() - now)));
}

let wanted = [];   // setting names the page asked about

// Settings as the simulator resolved them. Also works after a failed start
// if the worldfile itself was read; otherwise returns {}.
function readProperties() {
  const properties = {};
  try {
    for (const key of wanted) {
      const v = pw.ccall('pw_property', 'string', ['string'], [key]);
      if (v !== '') properties[key] = v;
    }
  } catch {
    return {};
  }
  return properties;
}

async function start(msg) {
  wanted = msg.properties || [];
  pw = await createPolyworld({
    print: (s) => record(s),
    printErr: (s) => record(s),
  });

  const dir = '/worlds';
  const name = msg.name.replace(/[^\w.-]/g, '_') || 'world.wf';
  pw.FS.mkdir(dir);
  pw.FS.writeFile(`${dir}/${name}`, msg.text);

  const overrides = Object.entries(msg.overrides || {})
    .map(([k, v]) => `${k}=${String(v).replace(/\n/g, ' ')}`)
    .join('\n');
  pw.ccall('pw_init', 'number', ['string', 'string'], [`${dir}/${name}`, overrides]);

  postMessage({ type: 'ready', properties: readProperties() });
  lastTick = performance.now();
  tick();
}

onmessage = async (e) => {
  const msg = e.data;
  if (failed) return;
  try {
    switch (msg.type) {
      case 'start': await start(msg); break;
      case 'play': if (!ended) { playing = true; owed = 0; } break;
      case 'pause': playing = false; break;
      case 'step': if (!ended) runSteps(1); break;
      case 'rate': rate = msg.stepsPerSecond; owed = 0; break;
      case 'select': selected = msg.number; break;
    }
  } catch (err) {
    fail(err);
  }
};
