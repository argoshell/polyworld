// Part of the Polyworld WebAssembly port (https://github.com/argoshell/polyworld).
// Licensed under the Apple Public Source License 2.0; see LICENSE.txt.
//
// Polyworld in the browser: the simulation runs in a Web Worker
// (sim-worker.js, WebAssembly); this page draws its snapshots with Three.js.

import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';

// Worldfile settings offered in the Settings form. Values are worldfile
// syntax; the simulator validates them (and reports any error) on restart.
const SETTINGS = [
  { key: 'WorldSize', label: 'World size', type: 'number', min: 5, step: 1, hint: 'Width of the square world' },
  { key: 'Edges', label: 'Edges', type: 'select',
    options: [['B', 'Walls'], ['W', 'Wrap around'], ['T', 'Drop-off (agents fall)'], ['S', 'Sticky walls']] },
  { key: 'InitAgents', label: 'Starting agents', type: 'number', min: 0, step: 1 },
  { key: 'MinAgents', label: 'Min agents', type: 'number', min: 0, step: 1, hint: 'Below this, new agents are created' },
  { key: 'MaxAgents', label: 'Max agents', type: 'number', min: 1, step: 1, hint: 'No births above this' },
  { key: 'MinFood', label: 'Min food', type: 'number', min: 0, step: 1 },
  { key: 'MaxFood', label: 'Max food', type: 'number', min: 0, step: 1 },
  { key: 'FoodGrowthRate', label: 'Food growth', type: 'number', min: 0, step: 0.01, hint: 'Chance of new food each step (whole part: pieces per step)' },
  { key: 'AgentsAreFood', label: 'Dead agents become food', type: 'select',
    options: [['True', 'Yes'], ['False', 'No'], ['Fight', 'Only if killed in a fight']] },
  { key: 'MaxSteps', label: 'Stop after step', type: 'number', min: 0, step: 1, hint: '0 runs forever' },
  { key: 'InitSeed', label: 'Random seed', type: 'number', min: 0, step: 1, dice: true, hint: 'Same seed and settings give the same run' },
];
const SETTING_KEYS = SETTINGS.map((s) => s.key);
const EDITS_KEY = 'polyworld.edits.v1';

// ---------------------------------------------------------------------------
// Three.js scene
// ---------------------------------------------------------------------------
const view = document.getElementById('view');
const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
view.appendChild(renderer.domElement);

const scene = new THREE.Scene();
scene.background = new THREE.Color(0x0e1110);

const camera = new THREE.PerspectiveCamera(45, 1, 0.1, 2000);
const controls = new OrbitControls(camera, renderer.domElement);
controls.enableDamping = true;
controls.maxPolarAngle = Math.PI * 0.49;

scene.add(new THREE.HemisphereLight(0xe8f0ff, 0x2a3324, 1.4));
const sun = new THREE.DirectionalLight(0xffffff, 1.6);
sun.position.set(0.4, 1, 0.3);
scene.add(sun);

// The agent mesh (etc/objects/agent.obj): a tapered prism, unit size,
// nose (front) toward -z. Split so the nose can have its own colour.
function prism(outline) {
  const shape = new THREE.Shape(outline.map(([x, z]) => new THREE.Vector2(x, -z)));
  const geo = new THREE.ExtrudeGeometry(shape, { depth: 1, bevelEnabled: false });
  geo.rotateX(-Math.PI / 2);   // extrude along +y; shape (x, -z) -> world (x, z)
  geo.translate(0, -0.5, 0);
  return geo;
}
const noseGeo = prism([[-0.25, -0.5], [0.25, -0.5], [0.28125, -0.375], [-0.28125, -0.375]]);
const bodyGeo = prism([[-0.28125, -0.375], [0.28125, -0.375], [0.5, 0.5], [-0.5, 0.5]]);
const boxGeo = new THREE.BoxGeometry(1, 1, 1);

// Instanced meshes that grow as needed.
function makeInstanced(geo, capacity) {
  const mesh = new THREE.InstancedMesh(geo, new THREE.MeshLambertMaterial(), capacity);
  mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  mesh.setColorAt(0, new THREE.Color());
  mesh.count = 0;
  mesh.frustumCulled = false;
  scene.add(mesh);
  return mesh;
}
const meshes = {
  body: makeInstanced(bodyGeo, 512),
  nose: makeInstanced(noseGeo, 512),
  food: makeInstanced(boxGeo, 1024),
  brick: makeInstanced(boxGeo, 256),
};
function ensureCapacity(key, n) {
  const m = meshes[key];
  if (n <= m.instanceMatrix.count) return;
  scene.remove(m);
  m.dispose();
  meshes[key] = makeInstanced(m.geometry, Math.max(n, m.instanceMatrix.count * 2));
}

let ground = null;
let groundEdge = null;
let barrierGroup = null;
let barrierKey = '';
let worldSize = 0;

const selMarker = new THREE.Mesh(
  new THREE.RingGeometry(0.8, 1.0, 40),
  new THREE.MeshBasicMaterial({ color: 0x7fc38a, side: THREE.DoubleSide, transparent: true, opacity: 0.9 })
);
selMarker.rotation.x = -Math.PI / 2;
selMarker.visible = false;
scene.add(selMarker);

function setupWorld(W, groundRGB) {
  worldSize = W;
  ground = new THREE.Mesh(
    new THREE.PlaneGeometry(W, W),
    new THREE.MeshLambertMaterial({ color: new THREE.Color(...groundRGB) })
  );
  ground.rotation.x = -Math.PI / 2;
  ground.position.set(W / 2, 0, -W / 2);
  scene.add(ground);

  // A faint frame so the world edge reads against the background.
  groundEdge = new THREE.LineSegments(
    new THREE.EdgesGeometry(new THREE.PlaneGeometry(W, W)),
    new THREE.LineBasicMaterial({ color: 0x3a463d })
  );
  groundEdge.rotation.x = -Math.PI / 2;
  groundEdge.position.set(W / 2, 0.01, -W / 2);
  scene.add(groundEdge);

  fitCamera();
}

// Frame the whole world for the current window shape.
function fitCamera() {
  if (!worldSize) return;
  const W = worldSize;
  const R = W * 0.62;
  const fovV = camera.fov * Math.PI / 180;
  const fovH = 2 * Math.atan(Math.tan(fovV / 2) * camera.aspect);
  const dist = Math.max(R / Math.sin(fovV / 2), R / Math.sin(fovH / 2));
  const dir = new THREE.Vector3(0, 1.15, 0.85).normalize();
  controls.target.set(W / 2, 0, -W / 2);
  camera.position.copy(controls.target).addScaledVector(dir, dist);
  controls.update();
}

// Remove everything from the previous world.
function clearWorld() {
  for (const obj of [ground, groundEdge, barrierGroup]) {
    if (!obj) continue;
    scene.remove(obj);
    obj.traverse((o) => { o.geometry?.dispose(); o.material?.dispose(); });
  }
  ground = groundEdge = barrierGroup = null;
  barrierKey = '';
  worldSize = 0;
  for (const m of Object.values(meshes)) m.count = 0;
  agentNumbers = [];
  agentPositions = new Map();
  popHistory.length = 0;
  drawChart();
  for (const id of ['s-step', 's-agents', 's-born', 's-food', 's-sps']) setText(id, '–');
}

function updateBarriers(list, height) {
  const key = JSON.stringify(list);
  if (key === barrierKey) return;
  barrierKey = key;
  if (barrierGroup) scene.remove(barrierGroup);
  barrierGroup = new THREE.Group();
  for (const b of list) {
    const dx = b.xb - b.xa, dz = b.zb - b.za;
    const len = Math.hypot(dx, dz);
    const wall = new THREE.Mesh(
      new THREE.BoxGeometry(len, height, 0.15),
      new THREE.MeshLambertMaterial({ color: new THREE.Color(b.r, b.g, b.b) })
    );
    wall.position.set((b.xa + b.xb) / 2, height / 2, (b.za + b.zb) / 2);
    wall.rotation.y = -Math.atan2(dz, dx);
    barrierGroup.add(wall);
  }
  scene.add(barrierGroup);
}

// ---------------------------------------------------------------------------
// Snapshots from the worker
// ---------------------------------------------------------------------------
const tmp = new THREE.Object3D();
const color = new THREE.Color();
let agentNumbers = [];        // instance index -> agent number
let agentPositions = new Map();
let selected = -1;
let following = false;
const popHistory = [];           // [step, agents]

function applySnapshot(d) {
  const step = d[1], W = d[2];
  const nA = d[3], nF = d[4], nB = d[5], nBar = d[6];
  const AF = d[12], IF = d[13], BF = d[14];
  if (!ground) setupWorld(W, [d[9], d[10], d[11]]);

  let o = 16;
  ensureCapacity('body', nA);
  ensureCapacity('nose', nA);
  agentNumbers = new Array(nA);
  agentPositions = new Map();
  for (let i = 0; i < nA; i++, o += AF) {
    const num = d[o];
    agentNumbers[i] = num;
    agentPositions.set(num, { x: d[o + 1], y: d[o + 2], z: d[o + 3], yaw: d[o + 4], size: Math.max(d[o + 5], d[o + 7]) });
    tmp.position.set(d[o + 1], d[o + 2], d[o + 3]);
    tmp.rotation.set(0, d[o + 4] * Math.PI / 180, 0);
    tmp.scale.set(d[o + 5], d[o + 6], d[o + 7]);
    tmp.updateMatrix();
    meshes.body.setMatrixAt(i, tmp.matrix);
    meshes.nose.setMatrixAt(i, tmp.matrix);
    meshes.body.setColorAt(i, color.setRGB(d[o + 8], d[o + 9], d[o + 10]));
    meshes.nose.setColorAt(i, color.setRGB(d[o + 11], d[o + 12], d[o + 13]));
  }
  for (const key of ['body', 'nose']) {
    meshes[key].count = nA;
    meshes[key].instanceMatrix.needsUpdate = true;
    meshes[key].instanceColor.needsUpdate = true;
    // Three caches instanced bounds on first raycast; agents move, so refresh.
    meshes[key].computeBoundingSphere();
  }

  for (const [key, n] of [['food', nF], ['brick', nB]]) {
    ensureCapacity(key, n);
    const m = meshes[key];
    for (let i = 0; i < n; i++, o += IF) {
      tmp.position.set(d[o], d[o + 1], d[o + 2]);
      tmp.rotation.set(0, 0, 0);
      tmp.scale.set(d[o + 3], d[o + 4], d[o + 5]);
      tmp.updateMatrix();
      m.setMatrixAt(i, tmp.matrix);
      m.setColorAt(i, color.setRGB(d[o + 6], d[o + 7], d[o + 8]));
    }
    m.count = n;
    m.instanceMatrix.needsUpdate = true;
    m.instanceColor.needsUpdate = true;
  }

  const bars = [];
  for (let i = 0; i < nBar; i++, o += BF)
    bars.push({ xa: d[o], za: d[o + 1], xb: d[o + 2], zb: d[o + 3], r: d[o + 4], g: d[o + 5], b: d[o + 6] });
  updateBarriers(bars, d[8]);

  // Stats + chart
  setText('s-step', step.toLocaleString());
  setText('s-agents', nA);
  setText('s-born', d[7].toLocaleString());
  setText('s-food', nF);
  if (!popHistory.length || popHistory[popHistory.length - 1][0] !== step) {
    popHistory.push([step, nA]);
    if (popHistory.length > 1200) popHistory.splice(0, popHistory.length - 1200);
    drawChart();
  }

  updateSelection();
}

function setText(id, v) { document.getElementById(id).textContent = v; }

function drawChart() {
  const c = document.getElementById('chart');
  const g = c.getContext('2d');
  g.clearRect(0, 0, c.width, c.height);
  if (popHistory.length < 2) return;
  const s0 = popHistory[0][0], s1 = popHistory[popHistory.length - 1][0];
  const maxA = Math.max(10, ...popHistory.map(h => h[1])) * 1.1;
  g.strokeStyle = '#7fc38a';
  g.lineWidth = 2;
  g.beginPath();
  popHistory.forEach(([s, a], i) => {
    const x = (s - s0) / Math.max(1, s1 - s0) * (c.width - 4) + 2;
    const y = c.height - 4 - a / maxA * (c.height - 8);
    i ? g.lineTo(x, y) : g.moveTo(x, y);
  });
  g.stroke();
  g.fillStyle = '#8e9892';
  g.font = '20px system-ui';
  g.fillText(Math.round(maxA / 1.1), 6, 22);
}

// ---------------------------------------------------------------------------
// Selection, retina, follow
// ---------------------------------------------------------------------------
const raycaster = new THREE.Raycaster();
const pointer = new THREE.Vector2();
let downAt = null;

renderer.domElement.addEventListener('pointerdown', (e) => { downAt = [e.clientX, e.clientY]; });
renderer.domElement.addEventListener('pointerup', (e) => {
  if (!downAt || Math.hypot(e.clientX - downAt[0], e.clientY - downAt[1]) > 4) return;   // a drag, not a click
  const rect = renderer.domElement.getBoundingClientRect();
  pointer.set(((e.clientX - rect.left) / rect.width) * 2 - 1, -((e.clientY - rect.top) / rect.height) * 2 + 1);
  raycaster.setFromCamera(pointer, camera);
  const hits = raycaster.intersectObjects([meshes.body, meshes.nose]);
  if (hits.length) select(agentNumbers[hits[0].instanceId]);
});

function select(num) {
  selected = num;
  worker?.postMessage({ type: 'select', number: num });
  document.getElementById('agent-none').hidden = num >= 0;
  document.getElementById('agent-info').hidden = num < 0;
  if (num < 0) setFollow(false);
  updateSelection();
}

function setFollow(on) {
  following = on;
  document.getElementById('follow').classList.toggle('active', on);
}

let lastFollowPos = null;
function updateSelection() {
  const a = selected >= 0 ? agentPositions.get(selected) : null;
  selMarker.visible = !!a;
  if (selected >= 0 && !a) {
    setText('a-num', `${selected} (died)`);
    retinaCanvas.getContext('2d').clearRect(0, 0, retinaCanvas.width, retinaCanvas.height);
    setFollow(false);
    return;
  }
  if (!a) return;
  selMarker.position.set(a.x, 0.02, a.z);
  const s = a.size * 0.9 + 0.3;
  selMarker.scale.set(s, s, s);
  setText('a-num', selected);
  setText('a-pos', `${a.x.toFixed(1)}, ${(-a.z).toFixed(1)}`);
  setText('a-yaw', `${(((a.yaw % 360) + 360) % 360).toFixed(0)}°`);

  if (following) {
    if (lastFollowPos) {
      const dx = a.x - lastFollowPos.x, dz = a.z - lastFollowPos.z;
      camera.position.x += dx; camera.position.z += dz;
      controls.target.x += dx; controls.target.z += dz;
    }
    lastFollowPos = { x: a.x, z: a.z };
  } else {
    lastFollowPos = null;
  }
}

const retinaCanvas = document.getElementById('retina');
const retinaSrc = document.createElement('canvas');
function drawRetina(rgba) {
  const w = rgba.length / 4;
  retinaSrc.width = w;
  retinaSrc.height = 1;
  const img = new ImageData(new Uint8ClampedArray(rgba.buffer, rgba.byteOffset, rgba.length), w, 1);
  retinaSrc.getContext('2d').putImageData(img, 0, 0);
  const g = retinaCanvas.getContext('2d');
  g.imageSmoothingEnabled = false;
  g.drawImage(retinaSrc, 0, 0, retinaCanvas.width, retinaCanvas.height);
}

document.getElementById('follow').addEventListener('click', () => {
  setFollow(!following);
  const a = agentPositions.get(selected);
  if (following && a) {
    // Move in close behind the agent.
    const back = new THREE.Vector3(Math.sin(a.yaw * Math.PI / 180), 0, Math.cos(a.yaw * Math.PI / 180));
    controls.target.set(a.x, 0, a.z);
    camera.position.set(a.x + back.x * 12, 9, a.z + back.z * 12);
    lastFollowPos = { x: a.x, z: a.z };
  }
});
document.getElementById('deselect').addEventListener('click', () => select(-1));
document.getElementById('fit').addEventListener('click', () => { setFollow(false); fitCamera(); });

// ---------------------------------------------------------------------------
// Running a world: one worker per run
// ---------------------------------------------------------------------------
const playBtn = document.getElementById('play');
const stepBtn = document.getElementById('step');
const rateSel = document.getElementById('rate');
let worker = null;
let playing = false;

let worlds = [];              // from build/worlds/worlds.json
let world = null;             // the selected entry
let userOverrides = {};       // settings the user changed, { Key: 'value' }
let resolved = {};            // setting values the last good run reported
const dirty = new Set();      // settings edited in the form since then
const builtinText = new Map();
const edits = loadEdits();    // edited worldfile text by world id

function loadEdits() {
  try { return JSON.parse(localStorage.getItem(EDITS_KEY)) || {}; } catch { return {}; }
}
function saveEdits() {
  try { localStorage.setItem(EDITS_KEY, JSON.stringify(edits)); } catch { /* private mode */ }
}

async function getBuiltinText(w) {
  if (!builtinText.has(w.id)) {
    const r = await fetch(`build/worlds/${w.file}`);
    if (!r.ok) throw new Error(`Couldn't load ${w.file} (${r.status})`);
    builtinText.set(w.id, await r.text());
  }
  return builtinText.get(w.id);
}

function setPlaying(on) {
  playing = on;
  playBtn.textContent = on ? 'Pause' : 'Play';
  playBtn.classList.toggle('primary', !on);
  worker?.postMessage({ type: on ? 'play' : 'pause' });
}

function showError(message, log) {
  document.getElementById('error-box').hidden = !message;
  setText('error-message', message || '');
  setText('error-log', log || '');
  document.getElementById('error-box').querySelector('details').hidden = !log;
}

function viewMessage(text) {
  const el = document.getElementById('view-message');
  el.hidden = !text;
  el.textContent = text || '';
}

async function startWorld() {
  if (worker) worker.terminate();
  worker = null;
  setPlaying(false);
  playBtn.disabled = stepBtn.disabled = true;
  select(-1);
  clearWorld();
  showError(null);
  updateWorldInfo();
  updateHash();
  setText('status', `Loading ${world.name}…`);
  viewMessage('Loading…');

  let text;
  try {
    text = edits[world.id] ?? await getBuiltinText(world);
  } catch (err) {
    showError(String(err.message || err));
    viewMessage('');
    return;
  }

  const w = new Worker(new URL('./sim-worker.js', import.meta.url), { type: 'module' });
  worker = w;
  w.onmessage = (e) => { if (worker === w) onWorkerMessage(e.data); };
  w.onerror = (e) => {
    if (worker !== w) return;
    showError(`The simulation worker failed: ${e.message || 'unknown error'}`);
    setText('status', 'Stopped.');
    viewMessage('');
  };
  w.postMessage({
    type: 'start',
    name: `${world.id}.wf`,
    text,
    overrides: { ...world.overrides, ...userOverrides },
    properties: SETTING_KEYS,
  });
}

function onWorkerMessage(msg) {
  if (msg.type === 'ready') {
    resolved = msg.properties;
    fillSettings();
    viewMessage('');
    playBtn.disabled = stepBtn.disabled = false;
    setText('status', `Running ${world.name}.`);
    worker.postMessage({ type: 'rate', stepsPerSecond: Number(rateSel.value) });
    setPlaying(true);
  } else if (msg.type === 'snapshot') {
    applySnapshot(msg.data);
    if (msg.retina) drawRetina(msg.retina);
    setText('s-sps', playing ? `${msg.stepsPerSecond.toFixed(0)} steps/s` : 'paused');
    if (msg.ended) {
      if (playing) setPlaying(false);
      playBtn.disabled = stepBtn.disabled = true;
      setText('status', `${world.name} reached its last step. Restart, or raise "Stop after step" in Settings.`);
    }
  } else if (msg.type === 'error') {
    setPlaying(false);
    playBtn.disabled = stepBtn.disabled = true;
    showError(msg.message, msg.log);
    if (msg.properties && Object.keys(msg.properties).length) resolved = msg.properties;
    fillSettings();
    setText('status', 'Stopped by an error.');
    viewMessage('This world stopped with an error. The details are under World in the panel.');
    document.getElementById('error-box').scrollIntoView({ block: 'nearest' });
    document.getElementById('settings-box').open = true;
  }
}

playBtn.addEventListener('click', () => setPlaying(!playing));
stepBtn.addEventListener('click', () => worker?.postMessage({ type: 'step' }));
rateSel.addEventListener('change', () =>
  worker?.postMessage({ type: 'rate', stepsPerSecond: Number(rateSel.value) }));

// ---------------------------------------------------------------------------
// World picker, settings, URL
// ---------------------------------------------------------------------------
const worldSel = document.getElementById('world');
const fieldsEl = document.getElementById('settings-fields');
const applyBtn = document.getElementById('apply');
const resetBtn = document.getElementById('reset-settings');

function updateWorldInfo() {
  worldSel.value = world.id;
  setText('world-summary', world.summary || '');
  document.getElementById('world-modified').hidden = !(world.id in edits);
}

// URL: #world=<id>&Key=Value... (the user's changed settings). Any worldfile
// setting may be given there, not only those in the form.
function updateHash() {
  const p = new URLSearchParams({ world: world.id, ...userOverrides });
  window.history.replaceState(null, '', `#${p}`);
}
function readHash() {
  const p = new URLSearchParams(location.hash.slice(1));
  const overrides = {};
  for (const [k, v] of p) {
    if (k !== 'world' && /^[A-Za-z]\w*$/.test(k)) overrides[k] = v;
  }
  return { id: p.get('world'), overrides };
}

function buildSettingsForm() {
  for (const s of SETTINGS) {
    const row = document.createElement('label');
    row.className = 'field';
    row.dataset.key = s.key;
    const name = document.createElement('span');
    name.className = 'name';
    name.textContent = s.label;
    if (s.hint) row.title = s.hint;
    let input;
    if (s.type === 'select') {
      input = document.createElement('select');
      input.add(new Option('(unknown)', ''));   // until the world reports its value
      for (const [value, label] of s.options) input.add(new Option(label, value));
    } else {
      input = document.createElement('input');
      input.type = 'number';
      input.placeholder = 'unknown';
      if (s.min !== undefined) input.min = s.min;
      if (s.step !== undefined) input.step = s.step;
    }
    input.name = s.key;
    row.append(name, input);
    if (s.dice) {
      const dice = document.createElement('button');
      dice.type = 'button';
      dice.className = 'dice';
      dice.title = 'Pick a random seed';
      dice.textContent = 'Random';
      dice.addEventListener('click', (e) => {
        e.preventDefault();
        input.value = String(1 + Math.floor(Math.random() * 999999));
        dirty.add(s.key);
        onSettingsInput();
      });
      row.append(dice);
    }
    fieldsEl.append(row);
  }
}

// The value a setting has in the current configuration, if known.
function currentValue(key) {
  return userOverrides[key] ?? world?.overrides?.[key] ?? resolved[key] ?? '';
}

// Show the values the simulation is running with (or, after an error, the
// ones it was asked to use).
function fillSettings() {
  dirty.clear();
  for (const s of SETTINGS) {
    const input = fieldsEl.querySelector(`[name="${s.key}"]`);
    const v = currentValue(s.key);
    if (s.type === 'select' && v && ![...input.options].some((o) => o.value === v)) {
      input.add(new Option(v, v));   // a value the form doesn't list
    }
    input.value = s.type === 'number' && v !== '' ? String(Number(v)) : v;
  }
  onSettingsInput();
}

function pendingChanges() {
  const changes = {};
  for (const s of SETTINGS) {
    if (!dirty.has(s.key)) continue;
    const input = fieldsEl.querySelector(`[name="${s.key}"]`);
    const was = currentValue(s.key);
    const now = input.value.trim();
    if (now === '') continue;
    const same = s.type === 'number' ? Number(now) === Number(was) : now === was;
    if (!same) changes[s.key] = now;
  }
  return changes;
}

function onSettingsInput() {
  const pending = pendingChanges();
  for (const row of fieldsEl.children) {
    const key = row.dataset.key;
    row.classList.toggle('changed', key in userOverrides || key in pending);
  }
  applyBtn.disabled = Object.keys(pending).length === 0;
  resetBtn.disabled = Object.keys(userOverrides).length === 0 && applyBtn.disabled;
  const extra = Object.keys(userOverrides).filter((k) => !SETTING_KEYS.includes(k));
  setText('settings-extra', extra.length ? `Also set from the link: ${extra.map((k) => `${k} ${userOverrides[k]}`).join(', ')}` : '');
}

fieldsEl.addEventListener('input', (e) => {
  const key = e.target.closest('.field')?.dataset.key;
  if (key) dirty.add(key);
  onSettingsInput();
});
fieldsEl.addEventListener('change', (e) => {   // selects fire change, not always input
  const key = e.target.closest('.field')?.dataset.key;
  if (key) dirty.add(key);
  onSettingsInput();
});
document.getElementById('settings').addEventListener('submit', (e) => {
  e.preventDefault();
  Object.assign(userOverrides, pendingChanges());
  startWorld();
});
resetBtn.addEventListener('click', () => {
  userOverrides = {};
  resolved = {};
  startWorld();
});
document.getElementById('restart').addEventListener('click', () => startWorld());

worldSel.addEventListener('change', () => {
  world = worlds.find((w) => w.id === worldSel.value);
  userOverrides = {};
  resolved = {};
  startWorld();
});

document.getElementById('world-revert').addEventListener('click', () => {
  delete edits[world.id];
  saveEdits();
  resolved = {};
  startWorld();
});

// ---------------------------------------------------------------------------
// Worldfile editor
// ---------------------------------------------------------------------------
const editor = document.getElementById('editor');
const editorText = document.getElementById('editor-text');

document.getElementById('edit-worldfile').addEventListener('click', async () => {
  setText('editor-title', `Worldfile: ${world.name}`);
  const active = { ...world.overrides, ...userOverrides };
  const list = Object.entries(active).map(([k, v]) => `${k} ${v}`).join(', ');
  document.getElementById('editor-overrides').hidden = !list;
  setText('editor-overrides', list
    ? `Also applied on top of this file, so the same settings here have no effect: ${list}. Change those in Settings.`
    : '');
  editorText.value = edits[world.id] ?? await getBuiltinText(world);
  editor.showModal();
  editorText.focus();
});
document.getElementById('editor-revert').addEventListener('click', async () => {
  editorText.value = await getBuiltinText(world);
});
document.getElementById('editor-load').addEventListener('click', () => document.getElementById('editor-file').click());
document.getElementById('editor-file').addEventListener('change', async (e) => {
  const file = e.target.files[0];
  if (file) editorText.value = await file.text();
  e.target.value = '';
});
document.getElementById('editor-download').addEventListener('click', () => {
  const url = URL.createObjectURL(new Blob([editorText.value], { type: 'text/plain' }));
  const a = Object.assign(document.createElement('a'), { href: url, download: `${world.id}.wf` });
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});
document.getElementById('editor-apply').addEventListener('click', async () => {
  const text = editorText.value;
  if (text === await getBuiltinText(world)) delete edits[world.id];
  else edits[world.id] = text;
  saveEdits();
  editor.close();
  resolved = {};
  startWorld();
});

// ---------------------------------------------------------------------------
// Start up
// ---------------------------------------------------------------------------
async function init() {
  buildSettingsForm();
  try {
    const r = await fetch('build/worlds/worlds.json');
    if (!r.ok) throw new Error(`worlds.json: ${r.status}`);
    const manifest = await r.json();
    worlds = manifest.worlds;
    worldSel.innerHTML = '';
    for (const w of worlds) worldSel.add(new Option(w.name, w.id));
    worldSel.disabled = false;

    const fromHash = readHash();
    world = worlds.find((w) => w.id === fromHash.id) || worlds.find((w) => w.id === manifest.default) || worlds[0];
    userOverrides = fromHash.id === world.id ? fromHash.overrides : {};
  } catch (err) {
    showError(`Couldn't load the list of worlds: ${err.message || err}`);
    setText('status', 'Stopped.');
    return;
  }
  startWorld();
}
init();

// ---------------------------------------------------------------------------
// Render loop
// ---------------------------------------------------------------------------
function resize() {
  const w = view.clientWidth, h = view.clientHeight;
  renderer.setSize(w, h, false);
  renderer.domElement.style.width = w + 'px';
  renderer.domElement.style.height = h + 'px';
  camera.aspect = w / Math.max(1, h);
  camera.updateProjectionMatrix();
}
new ResizeObserver(resize).observe(view);
resize();

renderer.setAnimationLoop(() => {
  controls.update();
  renderer.render(scene, camera);
});
