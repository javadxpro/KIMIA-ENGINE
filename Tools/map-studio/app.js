import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { TransformControls } from 'three/addons/controls/TransformControls.js';
import { OBJExporter } from 'three/addons/exporters/OBJExporter.js';

/* ---------------- basic setup ---------------- */
const viewport = document.getElementById('viewport');
const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
viewport.appendChild(renderer.domElement);

const scene = new THREE.Scene();
scene.background = new THREE.Color(0x9fb8cc);
scene.fog = new THREE.Fog(0x9fb8cc, 120, 400);

const camera = new THREE.PerspectiveCamera(50, 1, 0.1, 1000);
camera.position.set(52, 42, 58);

const orbit = new OrbitControls(camera, renderer.domElement);
orbit.target.set(0, 2, 0);
orbit.enableDamping = true;
orbit.maxPolarAngle = Math.PI * 0.495;
orbit.minDistance = 3;
orbit.maxDistance = 260;

scene.add(new THREE.HemisphereLight(0xcfe4f5, 0x5c5548, 1.0));
const sun = new THREE.DirectionalLight(0xfff2dd, 1.6);
sun.position.set(-60, 80, 40);
sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
sun.shadow.camera.left = -80; sun.shadow.camera.right = 80;
sun.shadow.camera.top = 80; sun.shadow.camera.bottom = -80;
scene.add(sun);

const grid = new THREE.GridHelper(120, 120, 0x55606b, 0x444c56);
grid.position.y = 0.02;
scene.add(grid);

const modelGroup = new THREE.Group();
modelGroup.name = 'street_iran_map';
scene.add(modelGroup);
const refGroup = new THREE.Group();
refGroup.name = 'photo_references';
scene.add(refGroup);

/* ---------------- data model ---------------- */
let uid = 1;
const objects = []; // {id,name,type,pos,rot,size,color,texture}
const meshes = new Map(); // id -> Object3D
let selectedId = null;

const TEX_LIST = ['asphalt.png', 'brick.png', 'cement.png', 'tile.png', 'metal.png', 'wood.png', 'gold.png', 'foliage.png', 'glass.png'];
const texLoader = new THREE.TextureLoader();
const texCache = new Map();
function getTexture(url) {
  if (!texCache.has(url)) {
    const t = texLoader.load(url);
    t.wrapS = t.wrapT = THREE.RepeatWrapping;
    t.colorSpace = THREE.SRGBColorSpace;
    texCache.set(url, t);
  }
  return texCache.get(url);
}

function unitGeo(type) {
  if (type === 'box') return new THREE.BoxGeometry(1, 1, 1);
  if (type === 'cyl') return new THREE.CylinderGeometry(0.5, 0.5, 1, 24);
  if (type === 'plane') { const g = new THREE.PlaneGeometry(1, 1); g.rotateX(-Math.PI / 2); return g; }
  return null;
}

function buildTreeMesh() {
  const g = new THREE.Group();
  const trunk = new THREE.Mesh(new THREE.CylinderGeometry(0.32, 0.5, 2.8, 10), new THREE.MeshStandardMaterial({ color: 0x6b4a2c, roughness: 0.95 }));
  trunk.position.y = 1.4; trunk.castShadow = true;
  const fol = new THREE.Mesh(new THREE.IcosahedronGeometry(2.9, 1), new THREE.MeshStandardMaterial({ color: 0x2e6b2e, roughness: 0.9, flatShading: true }));
  fol.position.y = 5.4; fol.castShadow = true;
  g.add(trunk, fol);
  return g;
}

function syncMesh(o) {
  let m = meshes.get(o.id);
  if (!m) {
    if (o.type === 'tree') { m = buildTreeMesh(); }
    else {
      const mat = new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: 0.85, metalness: 0.02 });
      m = new THREE.Mesh(unitGeo(o.type), mat);
      m.castShadow = o.type !== 'plane';
      m.receiveShadow = true;
    }
    m.name = o.name;
    m.userData.id = o.id;
    modelGroup.add(m);
    meshes.set(o.id, m);
  }
  m.name = o.name;
  const r = THREE.MathUtils.degToRad;
  if (o.type === 'box') {
    m.scale.set(o.size[0], o.size[1], o.size[2]);
    m.position.set(o.pos[0], o.pos[1] + o.size[1] / 2, o.pos[2]);
  } else if (o.type === 'cyl') {
    m.scale.set(o.size[0] * 2, o.size[1], o.size[0] * 2);
    m.position.set(o.pos[0], o.pos[1] + o.size[1] / 2, o.pos[2]);
  } else if (o.type === 'plane') {
    m.scale.set(o.size[0], 1, o.size[1]);
    m.position.set(o.pos[0], o.pos[1], o.pos[2]);
  } else if (o.type === 'tree') {
    m.scale.setScalar(o.size[0] / 7.6);
    m.position.set(o.pos[0], o.pos[1], o.pos[2]);
    if (m.children[0]) m.children[0].material.name = 'mat_' + o.id + '_trunk';
    if (m.children[1]) {
      m.children[1].material.name = 'mat_' + o.id + '_fol';
      m.children[1].material.color.set(o.color);
    }
  }
  m.rotation.set(r(o.rot[0]), r(o.rot[1]), r(o.rot[2]));
  if (o.type !== 'tree') {
    const mat = m.material;
    mat.color.set(o.color);
    const url = o.texture ? (o.texture.startsWith('ref:') ? '/ref/' + o.texture.slice(4) : '/tex/' + o.texture) : null;
    if (url) { mat.map = getTexture(url); mat.color.set(0xffffff); }
    else mat.map = null;
    mat.needsUpdate = true;
    mat.name = 'mat_' + o.id;
  }
  return m;
}

function syncFromMesh(o) {
  const m = meshes.get(o.id);
  if (!m) return;
  const d = THREE.MathUtils.radToDeg;
  o.rot = [d(m.rotation.x), d(m.rotation.y), d(m.rotation.z)];
  if (o.type === 'box') {
    o.size = [Math.abs(m.scale.x), Math.abs(m.scale.y), Math.abs(m.scale.z)];
    o.pos = [m.position.x, m.position.y - o.size[1] / 2, m.position.z];
  } else if (o.type === 'cyl') {
    o.size = [Math.abs(m.scale.x) / 2, Math.abs(m.scale.y)];
    o.pos = [m.position.x, m.position.y - o.size[1] / 2, m.position.z];
  } else if (o.type === 'plane') {
    o.size = [Math.abs(m.scale.x), Math.abs(m.scale.z)];
    o.pos = [m.position.x, m.position.y, m.position.z];
  } else if (o.type === 'tree') {
    o.size = [Math.abs(m.scale.x) * 7.6];
    o.pos = [m.position.x, m.position.y, m.position.z];
  }
}

function addObject(partial) {
  const o = Object.assign({
    id: uid++, name: 'شیء ' + uid, type: 'box',
    pos: [0, 0, 0], rot: [0, 0, 0], size: [4, 3, 4],
    color: '#b9b3a6', texture: null
  }, partial);
  objects.push(o);
  syncMesh(o);
  save();
  refreshList();
  return o;
}

function removeSelected() {
  if (selectedId == null) return;
  const m = meshes.get(selectedId);
  if (m) { modelGroup.remove(m); meshes.delete(selectedId); }
  const i = objects.findIndex(o => o.id === selectedId);
  if (i >= 0) objects.splice(i, 1);
  select(null);
  save(); refreshList();
}

function duplicateSelected() {
  const o = objects.find(x => x.id === selectedId);
  if (!o) return;
  const c = JSON.parse(JSON.stringify(o));
  c.id = uid++; c.name = o.name + ' (کپی)';
  c.pos = [o.pos[0] + 3, o.pos[1], o.pos[2] + 3];
  objects.push(c); syncMesh(c); save(); refreshList();
  select(c.id);
}

/* ---------------- selection + gizmo ---------------- */
const tcontrols = new TransformControls(camera, renderer.domElement);
tcontrols.setSize(0.9);
scene.add(tcontrols.getHelper());
tcontrols.addEventListener('dragging-changed', e => { orbit.enabled = !e.value; });
tcontrols.addEventListener('objectChange', () => {
  const o = objects.find(x => x.id === selectedId);
  if (o) { syncFromMesh(o); fillProps(o); save(); }
});

function select(id) {
  selectedId = id;
  const o = objects.find(x => x.id === id);
  if (o) {
    tcontrols.attach(meshes.get(o.id));
    fillProps(o);
  } else {
    tcontrols.detach();
    document.getElementById('propForm').innerHTML = '<div class="muted">روی شیء‌ای در صحنه کلیک کنید…</div>';
  }
  refreshList();
}

const raycaster = new THREE.Raycaster();
const mouse = new THREE.Vector2();
let downXY = null;
renderer.domElement.addEventListener('pointerdown', e => { downXY = [e.clientX, e.clientY]; });
renderer.domElement.addEventListener('pointerup', e => {
  if (!downXY) return;
  const dx = e.clientX - downXY[0], dy = e.clientY - downXY[1];
  downXY = null;
  if (dx * dx + dy * dy > 25) return; // was a drag
  const rect = renderer.domElement.getBoundingClientRect();
  mouse.x = ((e.clientX - rect.left) / rect.width) * 2 - 1;
  mouse.y = -((e.clientY - rect.top) / rect.height) * 2 + 1;
  raycaster.setFromCamera(mouse, camera);
  const hits = raycaster.intersectObjects(modelGroup.children, true);
  if (hits.length) {
    let m = hits[0].object;
    while (m && m.userData.id == null && m.parent) m = m.parent;
    select(m && m.userData.id != null ? m.userData.id : null);
  } else select(null);
});

/* ---------------- UI: list + props ---------------- */
const TYPE_FA = { box: 'جعبه', cyl: 'استوانه', plane: 'صفحه', tree: 'درخت' };

function refreshList() {
  const ul = document.getElementById('objList');
  ul.innerHTML = '';
  for (const o of objects) {
    const li = document.createElement('li');
    li.className = o.id === selectedId ? 'sel' : '';
    const sw = document.createElement('span');
    sw.className = 'swatch';
    sw.style.background = o.color;
    li.appendChild(sw);
    li.appendChild(document.createTextNode(o.name + ' — ' + (TYPE_FA[o.type] || o.type)));
    li.onclick = () => select(o.id);
    ul.appendChild(li);
  }
}

function esc(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

function fillProps(o) {
  const f = document.getElementById('propForm');
  const sizeInputs = {
    box: [['عرض W', 0], ['ارتفاع H', 1], ['عمق D', 2]],
    cyl: [['شعاع R', 0], ['ارتفاع H', 1]],
    plane: [['عرض W', 0], ['عمق D', 1]],
    tree: [['ارتفاع H', 0]]
  }[o.type];
  f.innerHTML = `
    <label>نام</label><input id="p_name" value="${esc(o.name)}">
    <label>موقعیت (متر)</label>
    <div class="row3">
      <input id="p_px" type="number" step="0.1" value="${o.pos[0]}"><input id="p_py" type="number" step="0.1" value="${o.pos[1]}"><input id="p_pz" type="number" step="0.1" value="${o.pos[2]}">
    </div>
    <label>چرخش (درجه)</label>
    <div class="row3">
      <input id="p_rx" type="number" step="1" value="${o.rot[0]}"><input id="p_ry" type="number" step="1" value="${o.rot[1]}"><input id="p_rz" type="number" step="1" value="${o.rot[2]}">
    </div>
    <label>اندازه (متر)</label>
    <div class="row3">${sizeInputs.map(([t, i]) => `<input id="p_s${i}" type="number" step="0.1" min="0.05" title="${t}" placeholder="${t}" value="${o.size[i]}">`).join('')}</div>
    <label>رنگ</label>
    <div class="row2">
      <input id="p_color" type="color" value="${o.color}">
      <select id="p_tex">
        <option value="">بدون بافت</option>
        ${TEX_LIST.map(t => `<option value="${t}" ${o.texture === t ? 'selected' : ''}>${t}</option>`).join('')}
      </select>
    </div>`;
  const apply = () => {
    o.name = document.getElementById('p_name').value || o.name;
    o.pos = ['p_px', 'p_py', 'p_pz'].map(id => parseFloat(document.getElementById(id).value) || 0);
    o.rot = ['p_rx', 'p_ry', 'p_rz'].map(id => parseFloat(document.getElementById(id).value) || 0);
    sizeInputs.forEach(([, i]) => {
      const v = parseFloat(document.getElementById('p_s' + i).value);
      if (v > 0) o.size[i] = v;
    });
    o.color = document.getElementById('p_color').value;
    o.texture = document.getElementById('p_tex').value || null;
    syncMesh(o); refreshList(); save();
  };
  f.querySelectorAll('input,select').forEach(el => el.addEventListener('input', apply));
}

/* ---------------- toolbar ---------------- */
function toast(msg, ms = 2600) {
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(t._h);
  t._h = setTimeout(() => t.classList.remove('show'), ms);
}

function setMode(mode) {
  tcontrols.setMode(mode);
  document.querySelectorAll('button.mode').forEach(b => b.classList.remove('active'));
  document.getElementById({ translate: 'modeMove', rotate: 'modeRotate', scale: 'modeScale' }[mode]).classList.add('active');
}
document.getElementById('modeMove').onclick = () => setMode('translate');
document.getElementById('modeRotate').onclick = () => setMode('rotate');
document.getElementById('modeScale').onclick = () => setMode('scale');

document.getElementById('addBox').onclick = () => select(addObject({ name: 'جعبهٔ جدید', type: 'box', pos: [orbit.target.x, 0, orbit.target.z], size: [5, 4, 5], color: '#cbb894' }).id);
document.getElementById('addCyl').onclick = () => select(addObject({ name: 'استوانهٔ جدید', type: 'cyl', pos: [orbit.target.x, 0, orbit.target.z], size: [1, 5], color: '#d9d2bd' }).id);
document.getElementById('addPlane').onclick = () => select(addObject({ name: 'صفحهٔ جدید', type: 'plane', pos: [orbit.target.x, 0.05, orbit.target.z], size: [8, 8], color: '#6e6e6c' }).id);
document.getElementById('addTree').onclick = () => select(addObject({ name: 'درخت', type: 'tree', pos: [orbit.target.x, 0, orbit.target.z], size: [7.6], color: '#2e6b2e' }).id);
document.getElementById('del').onclick = removeSelected;
document.getElementById('dup').onclick = duplicateSelected;

function setView(pos, target = [0, 2, 0]) {
  camera.position.set(...pos);
  orbit.target.set(...target);
  orbit.update();
}
document.getElementById('viewTop').onclick = () => setView([0, 90, 0.01], [0, 0, 0]);
document.getElementById('viewFront').onclick = () => setView([0, 24, 85]);
document.getElementById('viewIso').onclick = () => setView([52, 42, 58]);

window.addEventListener('keydown', e => {
  if (e.target.tagName === 'INPUT' || e.target.tagName === 'SELECT') return;
  const k = e.key.toLowerCase();
  if (k === 'w') setMode('translate');
  else if (k === 'e') setMode('rotate');
  else if (k === 'r') setMode('scale');
  else if (k === 'delete' || k === 'backspace') removeSelected();
  else if (k === 'escape') select(null);
  else if (k === 't') document.getElementById('viewTop').click();
  else if (k === 'f') document.getElementById('viewFront').click();
  else if (k === 'i') document.getElementById('viewIso').click();
  else if (k === 'd' && (e.ctrlKey || e.metaKey)) { e.preventDefault(); duplicateSelected(); }
});

/* ---------------- references panel ---------------- */
const REFS = [
  ['01_tree_gate_ditch.jpg', '۰۱ — درخت، درِ لوزی، جوی'],
  ['02_mosque_husayniyya.jpg', '۰۲ — مسجد و ساختمان کاشی‌سفید'],
  ['03_sun_pole_house.jpg', '۰۳ — تیر/صندوق پستی، خانهٔ قرمز'],
  ['04_house_relief_left.jpg', '۰۴ — خانهٔ قرمز و تابلوی طلایی'],
  ['05_greencloth_cafe.jpg', '۰۵ — زیر پارچهٔ سبز، کافه'],
  ['06_mosque_relief_tree.jpg', '۰۶ — نمای کلی چهارراه'],
  ['07_mosque_cafe_row.jpg', '۰۷ — مسجد و ردیف کافه'],
  ['08_mosque_bakery_tree.jpg', '۰۸ — مسجد، کافه، مغازه‌ها']
];
{
  const box = document.getElementById('refs');
  REFS.forEach(([file, cap], i) => {
    const card = document.createElement('div');
    card.className = 'refcard';
    card.innerHTML = `<img src="/ref/${file}" alt="${cap}"><div class="cap">${cap}</div>`;
    card.querySelector('img').onclick = () => {
      document.getElementById('lightboxImg').src = '/ref/' + file;
      document.getElementById('lightbox').hidden = false;
    };
    const btn = document.createElement('button');
    btn.textContent = '➕ گذاشتن پلینِ مرجع در صحنه';
    btn.onclick = () => {
      const ang = (i / REFS.length) * Math.PI * 2;
      const r = 34;
      const o = addObject({
        name: 'مرجع ' + cap, type: 'box',
        pos: [Math.cos(ang) * r, 0, Math.sin(ang) * r],
        rot: [0, -THREE.MathUtils.radToDeg(ang) + 90, 0],
        size: [8, 6, 0.15], color: '#ffffff', texture: 'ref:' + file
      });
      select(o.id);
      toast('پلینِ مرجع اضافه شد');
    };
    card.appendChild(btn);
    box.appendChild(card);
  });
  document.getElementById('lightboxClose').onclick = () => { document.getElementById('lightbox').hidden = true; };
  document.getElementById('lightbox').onclick = e => { if (e.target.id === 'lightbox') e.currentTarget.hidden = true; };
}

/* ---------------- export / save ---------------- */
function download(name, text, mime = 'text/plain') {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([text], { type: mime }));
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 4000);
}

function toMTL() {
  let s = '# Map Studio MTL — street_iran_map\n';
  for (const o of objects) {
    const c = new THREE.Color(o.color);
    if (o.type === 'tree') {
      s += `newmtl mat_${o.id}_trunk\nKd 0.42 0.29 0.17\nKa 0.1 0.1 0.1\nKs 0.02 0.02 0.02\nNs 8\n\n`;
      s += `newmtl mat_${o.id}_fol\nKd ${c.r.toFixed(3)} ${c.g.toFixed(3)} ${c.b.toFixed(3)}\nKa 0.1 0.1 0.1\nKs 0.02 0.02 0.02\nNs 8\n\n`;
      continue;
    }
    s += `newmtl mat_${o.id}\nKd ${c.r.toFixed(3)} ${c.g.toFixed(3)} ${c.b.toFixed(3)}\nKa 0.1 0.1 0.1\nKs 0.03 0.03 0.03\nNs 12\n`;
    if (o.texture && !o.texture.startsWith('ref:')) s += `map_Kd ${o.texture}\n`;
    s += '\n';
  }
  return s;
}

document.getElementById('exportObj').onclick = () => {
  try {
    // ASCII-safe object names for the KIMIA OBJ parser (names live in the JSON scene)
    const savedNames = [];
    modelGroup.traverse(m => {
      if (m.isMesh) {
        savedNames.push([m, m.name]);
        m.name = 'part_' + (m.userData.id != null ? m.userData.id : savedNames.length);
      }
    });
    const obj = new OBJExporter().parse(modelGroup);
    savedNames.forEach(([m, n]) => { m.name = n; });
    download('street_iran_map.obj', obj, 'text/plain');
    download('street_iran_map.mtl', toMTL(), 'text/plain');
    toast('OBJ + MTL دانلود شد — بافت‌ها (در صورت استفاده) کنار فایل‌ها لازم است');
  } catch (err) {
    toast('خطا در خروجی: ' + err.message);
  }
};

function sceneJSON() {
  return JSON.stringify({ version: 1, nextId: uid, objects }, null, 1);
}
document.getElementById('saveJson').onclick = () => {
  download('street_iran_map.json', sceneJSON(), 'application/json');
  toast('فایل صحنه ذخیره شد');
};
document.getElementById('loadJson').onclick = () => document.getElementById('fileInput').click();
document.getElementById('fileInput').onchange = e => {
  const f = e.target.files[0];
  if (!f) return;
  const rd = new FileReader();
  rd.onload = () => {
    try {
      const d = JSON.parse(rd.result);
      loadObjects(d);
      toast('صحنه بارگذاری شد');
    } catch (err) { toast('فایل نامعتبر است'); }
  };
  rd.readAsText(f);
  e.target.value = '';
};
document.getElementById('resetScene').onclick = () => {
  if (!confirm('صحنه به نقشهٔ اندازه‌دارِ اولیه برمی‌گردد؛ ادامه می‌دهید؟')) return;
  localStorage.removeItem('mapstudio-scene');
  loadObjects(preloadedScene());
  toast('صحنهٔ اولیه بازسازی شد');
};

let saveTimer = null;
function save() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => localStorage.setItem('mapstudio-scene', sceneJSON()), 400);
}

function loadObjects(d) {
  select(null);
  for (const [, m] of meshes) modelGroup.remove(m);
  meshes.clear();
  objects.length = 0;
  uid = d.nextId || 1;
  for (const o of d.objects) {
    objects.push(o);
    syncMesh(o);
    if (o.id >= uid) uid = o.id + 1;
  }
  refreshList();
  save();
}

/* ---------------- preloaded measured layout ---------------- */
function preloadedScene() {
  const P = (name, type, pos, rot, size, color, texture = null) =>
    ({ id: 0, name, type, pos, rot, size, color, texture });
  const list = [
    P('زمین ۶۰×۵۰', 'plane', [0, 0, 0], [0, 0, 0], [60, 50], '#b9b3a6'),
    P('خیابان غربی-شرقی', 'plane', [0, 0.04, 0], [0, 0, 0], [60, 9], '#6e6e6c', 'asphalt.png'),
    P('خیابان شمالی-جنوبی', 'plane', [0, 0.06, 0], [0, 0, 0], [9, 50], '#6e6e6c', 'asphalt.png'),
    // NW: mosque + cafe row
    P('مسجد (نمای زرد)', 'box', [-13, 0, -14], [0, 0, 0], [13, 6, 11], '#d9b872', 'brick.png'),
    P('مناره چپ', 'cyl', [-19.8, 0, -8.6], [0, 0, 0], [0.5, 10.5], '#e6ddc2', 'tile.png'),
    P('مناره راست', 'cyl', [-6.2, 0, -8.6], [0, 0, 0], [0.5, 10.5], '#e6ddc2', 'tile.png'),
    P('در قهوه‌ای مسجد', 'box', [-8.4, 0, -8.2], [0, 0, 0], [3, 3, 0.4], '#6b4630', 'metal.png'),
    P('ردیف کافه', 'box', [-22.5, 0, -13.5], [0, 0, 0], [14, 4.5, 10], '#cec2a6', 'brick.png'),
    P('طاق سفید (انتهای غرب)', 'box', [-29, 0, -13], [0, 0, 0], [2.5, 3.6, 8], '#f0eee6', 'cement.png'),
    // NE: shops
    P('مغازه سایبان سبز', 'box', [8, 0, -13], [0, 0, 0], [7, 4.5, 8], '#8fb892', 'brick.png'),
    P('مغازه سایبان آبی', 'box', [15.5, 0, -13], [0, 0, 0], [7, 4.5, 8], '#8faccd', 'brick.png'),
    P('مغازه تابلوی طلایی', 'box', [24, 0, -13], [0, 0, 0], [9, 5, 8], '#f2f0ea', 'tile.png'),
    P('تابلوی طلایی', 'box', [24, 3.6, -8.9], [0, 0, 0], [4.5, 1.8, 0.25], '#c8a040', 'metal.png'),
    // SW: alley (user correction — NOT husayniyya; shadowed shopfronts + alley gap)
    P('مغازه سایه‌دار ۱ (SW)', 'box', [-23, 0, 13], [0, 0, 0], [11, 4.5, 8], '#77726a', 'cement.png'),
    P('کوچه — اینجا خالی بگذارید', 'box', [-15, 0, 13], [0, 0, 0], [3, 0.2, 8], '#4b4740'),
    P('مغازه سایه‌دار ۲ (SW)', 'box', [-8, 0, 13], [0, 0, 0], [9, 4.5, 8], '#77726a', 'cement.png'),
    // SE: red house compound + tree
    P('خانه قرمز', 'box', [13, 0, 15], [0, 0, 0], [12, 7, 10], '#c9a98c', 'brick.png'),
    P('شیروانی قرمز', 'box', [13, 7.1, 15], [0, 0, 0], [13, 1.3, 11], '#b0483a', 'metal.png'),
    P('در لوزی سفید (شمال)', 'box', [21, 0, 9.8], [0, 0, 0], [4, 3, 0.4], '#efefe9', 'metal.png'),
    P('مغازه تابلوسبز', 'box', [26, 0, 11], [0, 0, 0], [5, 4, 6], '#d8d2c4', 'cement.png'),
    P('ایوان/سایبان (عکس ۱)', 'box', [7, 0, 17], [0, 0, 0], [5, 3.5, 6], '#e8e4da', 'cement.png'),
    P('در بزرگ لوزی (غرب)', 'box', [4.8, 0, 14], [0, 0, 0], [0.4, 3, 5], '#f2f0e6', 'metal.png'),
    P('درخت (گوشه چهارراه)', 'tree', [5.4, 0, 5.4], [0, 0, 0], [7.6], '#2e6b2e')
  ];
  list.forEach((o, i) => { o.id = i + 1; });
  return { version: 1, nextId: list.length + 1, objects: list };
}

/* ---------------- boot ---------------- */
function resize() {
  const w = viewport.clientWidth, h = viewport.clientHeight;
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
  renderer.setSize(w, h);
}
window.addEventListener('resize', resize);
resize();

(function boot() {
  const saved = localStorage.getItem('mapstudio-scene');
  if (saved) {
    try { loadObjects(JSON.parse(saved)); } catch { loadObjects(preloadedScene()); }
  } else {
    loadObjects(preloadedScene());
  }
  setMode('translate');
})();

renderer.setAnimationLoop(() => {
  orbit.update();
  renderer.render(scene, camera);
});
