// Polyworld in the browser: the simulation runs in a Web Worker
// (sim-worker.js, WebAssembly); this page draws its snapshots with Three.js.

import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';

const WORLDFILE = 'worldfiles/hello.wf';
// Run until stopped instead of hello.wf's 500 steps.
const OVERRIDES = 'MaxSteps=0';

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
  const edge = new THREE.LineSegments(
    new THREE.EdgesGeometry(new THREE.PlaneGeometry(W, W)),
    new THREE.LineBasicMaterial({ color: 0x3a463d })
  );
  edge.rotation.x = -Math.PI / 2;
  edge.position.set(W / 2, 0.01, -W / 2);
  scene.add(edge);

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
const history = [];           // [step, agents]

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
  if (!history.length || history[history.length - 1][0] !== step) {
    history.push([step, nA]);
    if (history.length > 1200) history.splice(0, history.length - 1200);
    drawChart();
  }

  updateSelection();
}

function setText(id, v) { document.getElementById(id).textContent = v; }

function drawChart() {
  const c = document.getElementById('chart');
  const g = c.getContext('2d');
  g.clearRect(0, 0, c.width, c.height);
  if (history.length < 2) return;
  const s0 = history[0][0], s1 = history[history.length - 1][0];
  const maxA = Math.max(10, ...history.map(h => h[1])) * 1.1;
  g.strokeStyle = '#7fc38a';
  g.lineWidth = 2;
  g.beginPath();
  history.forEach(([s, a], i) => {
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
  worker.postMessage({ type: 'select', number: num });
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
// Worker and controls
// ---------------------------------------------------------------------------
const worker = new Worker(new URL('./sim-worker.js', import.meta.url), { type: 'module' });
const playBtn = document.getElementById('play');
const stepBtn = document.getElementById('step');
let playing = false;

function setPlaying(on) {
  playing = on;
  playBtn.textContent = on ? 'Pause' : 'Play';
  playBtn.classList.toggle('primary', !on);
  worker.postMessage({ type: on ? 'play' : 'pause' });
}

playBtn.addEventListener('click', () => setPlaying(!playing));
stepBtn.addEventListener('click', () => worker.postMessage({ type: 'step' }));
document.getElementById('rate').addEventListener('change', (e) =>
  worker.postMessage({ type: 'rate', stepsPerSecond: Number(e.target.value) }));

worker.onmessage = (e) => {
  const msg = e.data;
  if (msg.type === 'ready') {
    playBtn.disabled = stepBtn.disabled = false;
    setText('status', `World: ${WORLDFILE}`);
    worker.postMessage({ type: 'rate', stepsPerSecond: Number(document.getElementById('rate').value) });
    setPlaying(true);
  } else if (msg.type === 'snapshot') {
    applySnapshot(msg.data);
    if (msg.retina) drawRetina(msg.retina);
    setText('s-sps', playing ? `${msg.stepsPerSecond.toFixed(0)} steps/s` : 'paused');
    if (msg.ended && playing) {
      setPlaying(false);
      setText('status', 'The simulation has ended.');
    }
  } else if (msg.type === 'error') {
    setText('status', `Error: ${msg.message}`);
  }
};
worker.onerror = (e) => setText('status', `Worker error: ${e.message}`);
worker.postMessage({ type: 'start', worldfile: WORLDFILE, overrides: OVERRIDES });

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
