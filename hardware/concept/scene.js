// Almanac concept render: the Rev 0 placement in an 86 x 136 x 17.5 mm case, with the final board's edges (user,
// 2026-12-25): USB-C centred on the bottom between two speaker grilles, the headphone jack near the bottom-left
// corner, power and volume on the right side.
// Units: mm. x right (seen from the front), y up, z toward the viewer of the front. Origin: the case's centre.
import * as THREE from 'three';
import { RoundedBoxGeometry } from 'three/addons/geometries/RoundedBoxGeometry.js';
import { Brush, Evaluator, SUBTRACTION, ADDITION } from 'three-bvh-csg';

const P = new URLSearchParams(location.search);
const VIEW = P.get('view') || 'front';
const MODULE = P.get('module') || 'flush';     // flush | long | none
const LIFT = +(P.get('lift') || 0);            // mm the cartridge is drawn pulled out
const W = 86, H = 136, D = 17.5;
const TOP = H / 2, BACK = -D / 2, FRONT = D / 2;
// case coordinates from the top-left corner seen from the front -> scene
const cx = (x) => x - W / 2, cy = (y) => TOP - y;
// board coordinates (place.py) -> case: the board sits 3 mm in from the case's left and top
const bx = (x) => cx(x + 3), by = (y) => cy(y + 3);

const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(1);
renderer.setSize(innerWidth, innerHeight);
renderer.outputColorSpace = THREE.SRGBColorSpace;
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 1.05;
document.body.appendChild(renderer.domElement);
const scene = new THREE.Scene();
scene.background = new THREE.Color(0xeceae6);

// ---------- materials ----------
const caseMat = new THREE.MeshStandardMaterial({ color: 0x8d9196, roughness: 0.55, metalness: 0.05 });
const frontMat = new THREE.MeshStandardMaterial({ color: 0x3b3f45, roughness: 0.6 });
const cartMat = new THREE.MeshStandardMaterial({ color: 0x2f5d73, roughness: 0.5 });
const cart2Mat = new THREE.MeshStandardMaterial({ color: 0x6b4c8a, roughness: 0.5 });
const darkMat = new THREE.MeshStandardMaterial({ color: 0x15171a, roughness: 0.7 });
const btnMat = new THREE.MeshStandardMaterial({ color: 0x2a2d31, roughness: 0.45 });
const irMat = new THREE.MeshPhysicalMaterial({ color: 0x3a0508, roughness: 0.15, clearcoat: 1, transmission: 0 });
const metalMat = new THREE.MeshStandardMaterial({ color: 0xb8bcc2, roughness: 0.3, metalness: 0.9 });

const ev = new Evaluator();
ev.attributes = ['position', 'normal'];
function brush(geom, x, y, z, mat) { const b = new Brush(geom, mat); b.position.set(x, y, z); b.updateMatrixWorld(); return b; }
const box = (w, h, d) => new THREE.BoxGeometry(w, h, d);
const rbox = (w, h, d, r, s = 4) => new RoundedBoxGeometry(w, h, d, s, r);

// ---------- the case ----------
// The front and back are two shells meeting at the board's plane; modelled as one body here.
let body = brush(rbox(W, H, D, 3.2, 6), 0, 0, 0, caseMat);
const BAY_W = 60, BAY_H = 26, BAY_FLOOR = BACK + 10.0;     // 10 mm deep behind the board (user: 17-18 mm thick)
body = ev.evaluate(body, brush(box(BAY_W, BAY_H + 10, (BAY_FLOOR - BACK) + 10), 0, TOP - BAY_H / 2 + 5,
    (BAY_FLOOR + BACK - 10) / 2, caseMat), SUBTRACTION);
// the case lip (user, 2026-12-25): the back covers the bay's lower 10 mm, like a GBA over its cartridges; 1.2 mm thick
const LIP_H = 10, LIP_T = 1.2;
body = ev.evaluate(body, brush(box(BAY_W + 0.4, LIP_H, LIP_T), 0, TOP - BAY_H + LIP_H / 2, BACK + LIP_T / 2, caseMat), ADDITION);
// screen window (LS044Q7DH01 active area 67.2 x 89.6, centred on the panel glass)
const SCR_X = bx(40.0), SCR_Y = by(57.4), SCR_W = 67.2, SCR_H = 89.6;
body = ev.evaluate(body, brush(box(SCR_W + 2.2, SCR_H + 2.2, 4), SCR_X, SCR_Y, FRONT, caseMat), SUBTRACTION);
// top edge: card slot and IR window opening; bottom: USB-C (centred); left: wheel slot; right: side-key openings
body = ev.evaluate(body, brush(box(12.5, 6, 1.4), bx(14.2), TOP, 3.2, caseMat), SUBTRACTION);
body = ev.evaluate(body, brush(box(30, 6, 4.2), bx(50), TOP, 3.3, caseMat), SUBTRACTION);
body = ev.evaluate(body, brush(rbox(9.2, 8, 3.4, 1.6, 3), 0, -TOP, -1.6, caseMat), SUBTRACTION);
const SIDE_KEYS = [[46, 7.5], [54, 7.5], [66, 10]];   // board y of vol +, vol -, power; key length
for (const [y, len] of SIDE_KEYS)
  body = ev.evaluate(body, brush(rbox(4, len + 0.8, 3.6, 1.2, 3), W / 2, by(y), 0.6, caseMat), SUBTRACTION);
body = ev.evaluate(body, brush(box(6, 14, 3.4), -W / 2, by(22), 0.6, caseMat), SUBTRACTION);
// stylus? not in the design yet
const bodyMesh = body; scene.add(bodyMesh);

// front bezel face (darker plate under the screen and buttons)
{
  const plate = new THREE.Mesh(rbox(W - 5, H - 5, 0.6, 0.29, 3), frontMat);
  plate.position.set(0, -0.5, FRONT - 0.25);
  const hole = brush(box(SCR_W + 2.2, SCR_H + 2.2, 3), SCR_X, SCR_Y, FRONT, frontMat);
  const pb = brush(plate.geometry, 0, -0.5, FRONT - 0.25, frontMat);
  scene.add(ev.evaluate(pb, hole, SUBTRACTION));
}
// the screen: the simulator's launcher on the 4.4" panel (240 x 320)
{
  const tex = new THREE.TextureLoader().load('screen.png', () => window.texReady = true);
  tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 8;
  tex.magFilter = THREE.LinearFilter;
  const m = new THREE.MeshStandardMaterial({ map: tex, roughness: 0.35, color: 0xd6d8cf, emissive: 0x1a1b17 });
  const s = new THREE.Mesh(new THREE.PlaneGeometry(SCR_W, SCR_H), m);
  s.position.set(SCR_X, SCR_Y, FRONT - 1.3); scene.add(s);
  const glass = new THREE.Mesh(new THREE.PlaneGeometry(SCR_W + 2.2, SCR_H + 2.2),
      new THREE.MeshPhysicalMaterial({ color: 0xffffff, transparent: true, opacity: 0.08, roughness: 0.05, clearcoat: 1 }));
  glass.position.set(SCR_X, SCR_Y, FRONT - 0.7); scene.add(glass);
}
// printed labels: a canvas decal over the front plate
function decal(w, h, draw, x, y, z, rotY = 0, ppm = 12) {
  const c = document.createElement('canvas'); c.width = w * ppm; c.height = h * ppm;
  const g = c.getContext('2d'); g.scale(ppm, ppm); draw(g);
  const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 8;
  const m = new THREE.Mesh(new THREE.PlaneGeometry(w, h), new THREE.MeshStandardMaterial({ map: t, transparent: true, roughness: 0.6 }));
  m.position.set(x, y, z); m.rotation.y = rotY; scene.add(m); return m;
}
decal(40, 6, (g) => {
  g.fillStyle = '#d9dade'; g.font = '600 4px Helvetica, Arial, sans-serif'; g.textAlign = 'center';
  g.textBaseline = 'middle'; g.fillText('Almanac', 20, 3);
}, SCR_X, SCR_Y + SCR_H / 2 + 4.6, FRONT + 0.07);

// ---------- buttons (Rev 0 placement) ----------
function button(x, y, r, mat = btnMat, h = 1.2) {
  const g = new THREE.CylinderGeometry(r - 0.5, r, h, 48); g.rotateX(Math.PI / 2);
  const m = new THREE.Mesh(g, mat); m.position.set(x, y, FRONT + h / 2 - 0.2); scene.add(m);
}
const apps = [[9, 110, 'Date Book'], [21, 110, 'Address'], [59, 110, 'To Do'], [71, 110, 'Memos']];
for (const [x, y] of apps) button(bx(x), by(y), 4.6);
// d-pad: a round rocker over SW7/9/10/11
{
  const g = new THREE.CylinderGeometry(9.2, 9.2, 1.6, 64); g.rotateX(Math.PI / 2);
  const m = new THREE.Mesh(g, btnMat); m.position.set(bx(40), by(116), FRONT + 0.6); scene.add(m);
  decal(19, 19, (g) => {
    g.fillStyle = '#9aa0a8';
    const tri = (cx, cy, a) => { g.save(); g.translate(cx, cy); g.rotate(a); g.beginPath(); g.moveTo(0, -1.4); g.lineTo(1.3, 0.9); g.lineTo(-1.3, 0.9); g.fill(); g.restore(); };
    tri(9.5, 3.0, 0); tri(9.5, 16, Math.PI); tri(3.0, 9.5, -Math.PI / 2); tri(16, 9.5, Math.PI / 2);
    g.beginPath(); g.arc(9.5, 9.5, 2.6, 0, 7); g.strokeStyle = '#5c6168'; g.lineWidth = 0.4; g.stroke();
  }, bx(40), by(116), FRONT + 1.42);
}
decal(W - 8, 30, (g) => {
  g.fillStyle = '#b9bcc2'; g.font = '2.1px Helvetica, Arial, sans-serif'; g.textAlign = 'center';
  // labels under the app buttons; positions relative to this decal's top-left (case x 4, y 106)
  for (const [x, y, t] of apps) g.fillText(t, x + 3 - 4, y + 3 - 106 + 7.2);
}, 0, cy(106 + 15), FRONT + 0.07);

// ---------- top edge parts ----------
{ const ir = new THREE.Mesh(box(29.6, 1.0, 4.0), irMat); ir.position.set(bx(50), TOP - 0.45, 3.3); scene.add(ir);
  const sd = new THREE.Mesh(box(12, 0.6, 1.0), darkMat); sd.position.set(bx(14.2), TOP - 1.2, 3.2); scene.add(sd); }
// USB-C receptacle, centred (for docking stations), and a speaker grille either side of it
{ const u = new THREE.Mesh(rbox(8.4, 4, 2.6, 1.2, 3), metalMat); u.position.set(0, -TOP + 2.2, -1.6); scene.add(u);
  const ui = new THREE.Mesh(rbox(7.0, 4.2, 1.4, 0.6, 3), darkMat); ui.position.set(0, -TOP + 2.15, -1.6); scene.add(ui);
  const holeG = new THREE.CylinderGeometry(0.55, 0.55, 0.4, 16);
  for (const side of [-1, 1]) for (let i = 0; i < 7; i++) for (let j = 0; j < 2; j++) {
    const h = new THREE.Mesh(holeG, darkMat);
    h.position.set(side * (11 + i * 1.9 + (j ? 0.95 : 0)), -TOP - 0.05, -1.6 + (j ? -0.85 : 0.85)); scene.add(h); } }
// 3.5 mm headphone jack: bottom edge near the left corner, 10 mm in from the side (user, 2026-12-25)
{ const ring = new THREE.CylinderGeometry(3.0, 3.0, 0.3, 32); const r = new THREE.Mesh(ring, metalMat);
  r.position.set(-W / 2 + 10, -TOP - 0.02, -1.6); scene.add(r);
  const hole = new THREE.Mesh(new THREE.CylinderGeometry(1.9, 1.9, 0.4, 32), darkMat);
  hole.position.set(-W / 2 + 10, -TOP - 0.1, -1.6); scene.add(hole); }
// side keys on the right: vol + and vol - above, power below (user, 2026-12-25)
for (const [y, len] of SIDE_KEYS) {
  const k = new THREE.Mesh(rbox(1.6, len, 2.8, 0.7, 3), y === 66 ? new THREE.MeshStandardMaterial({ color: 0x5a1f22, roughness: 0.45 }) : btnMat);
  k.position.set(W / 2 + 0.25, by(y), 0.6); scene.add(k); }
// brightness thumbwheel (left side, ribbed)
{ const g = new THREE.CylinderGeometry(6.5, 6.5, 2.8, 36); g.rotateX(Math.PI / 2);
  const wheel = new THREE.Mesh(g, btnMat); wheel.position.set(-W / 2 + 5.2, by(22), 0.6); scene.add(wheel);
  for (let i = 0; i < 36; i++) { const a = i / 36 * Math.PI * 2; const r = new THREE.Mesh(box(0.5, 0.6, 2.8), darkMat);
    r.position.set(-W / 2 + 5.2 + Math.cos(a) * 6.5, by(22) + Math.sin(a) * 6.5, 0.6); r.rotation.z = a; scene.add(r); } }

// ---------- the back ----------
// battery door (seam), NFC/Qi tap mark over the coil, wordmark
{
  const x0 = bx(0.5), x1 = bx(57.5), y0 = by(38), y1 = by(77);
  const seam = new THREE.LineSegments(new THREE.EdgesGeometry(box(x1 - x0, y0 - y1, 0.01)),
      new THREE.LineBasicMaterial({ color: 0x4b4f55 }));
  seam.position.set((x0 + x1) / 2, (y0 + y1) / 2, BACK - 0.02); scene.add(seam);
  const grip = decal(x1 - x0, y0 - y1, (g) => {
    const w = x1 - x0, h = y0 - y1;
    g.strokeStyle = '#6d7177'; g.lineWidth = 0.35;
    // tap mark over the coil (centred on the battery): an original symbol, a dot with three arcs
    const cxm = w / 2, cym = h / 2 - 2;
    g.fillStyle = '#6d7177'; g.beginPath(); g.arc(cxm - 4, cym, 1.0, 0, 7); g.fill();
    for (const r of [3, 5.5, 8]) { g.beginPath(); g.arc(cxm - 4, cym, r, -0.7, 0.7); g.stroke(); }
    g.fillStyle = '#5f6369'; g.font = '2.2px Helvetica, Arial, sans-serif'; g.textAlign = 'center';
    g.fillText('Tap here to beam or charge', cxm, cym + 12);
    // door catch
    g.fillStyle = '#7c8086'; for (let i = 0; i < 5; i++) g.fillRect(w / 2 - 6 + i * 3, h - 3.2, 1.6, 1.6);
  }, (x0 + x1) / 2, (y0 + y1) / 2, BACK - 0.05, Math.PI);
}
decal(40, 8, (g) => {
  g.fillStyle = '#5b5f65'; g.font = '600 3.6px Helvetica, Arial, sans-serif'; g.textAlign = 'center';
  g.fillText('Almanac', 20, 4); g.font = '1.7px Helvetica, Arial, sans-serif'; g.fillText('Concept · not final', 20, 6.6);
}, 0, -TOP + 14, BACK - 0.05, Math.PI);

// ---------- the module (cartridge) ----------
// Its board slides down into the slot board's socket; the shell is 59.4 wide and fills the 10 mm bay.
function cartridge(kind) {
  const g = new THREE.Group();
  const mat = kind === 'long' ? cart2Mat : cartMat;
  // the part showing above the lip at full depth; under the lip 1.4 mm thinner (docs/expansion.md)
  const inH = BAY_H - 0.6, depth = BAY_FLOOR - BACK - 0.3, upH = BAY_H - LIP_H, loH = LIP_H - 0.6, loD = depth - 1.4;
  const upper0 = new THREE.Mesh(rbox(BAY_W - 0.6, upH + 1, depth, 1.0, 3), mat);
  upper0.position.set(0, TOP - (upH + 1) / 2, BACK + depth / 2); g.add(upper0);
  const lower = new THREE.Mesh(rbox(BAY_W - 0.6, loH + 1, loD, 0.6, 3), mat);
  lower.position.set(0, TOP - BAY_H + 0.6 + (loH + 1) / 2, BAY_FLOOR - 0.3 - loD / 2); g.add(lower);
  // the detent notches, one in each side, 5 mm above the shell's bottom end; and the plug below the shell
  for (const sx of [-1, 1]) { const n = new THREE.Mesh(box(0.5, 2.0, loD - 1.2), darkMat);
    n.position.set(sx * ((BAY_W - 0.6) / 2 - 0.2), TOP - BAY_H + 5.6, lower.position.z); g.add(n); }
  const plug = new THREE.Mesh(box(17.25, 7, 1.6), new THREE.MeshStandardMaterial({ color: 0x2e6b3a, roughness: 0.6 }));
  plug.position.set(0, TOP - BAY_H + 0.6 - 3.5, BAY_FLOOR - 4.0); g.add(plug);
  const fingers = new THREE.Mesh(box(16.4, 3.8, 1.62), new THREE.MeshStandardMaterial({ color: 0xc9a23a, roughness: 0.3, metalness: 0.8 }));
  fingers.position.set(0, TOP - BAY_H + 0.6 - 7 + 1.9, BAY_FLOOR - 4.0); g.add(fingers);
  if (kind === 'flush') {
    // finger grip ridges at the top and a label
    g.add(decal(BAY_W - 12, 5, (c) => { c.fillStyle = '#21485b'; for (let i = 0; i < 4; i++) c.fillRect(0, 0.6 + i * 1.2, BAY_W - 12, 0.45); },
      0, TOP - 2.6, BACK - 0.03, Math.PI));
    g.add(decal(34, 8, (c) => { c.fillStyle = '#e8ecef'; c.fillRect(0, 0, 34, 8);
      c.fillStyle = '#1d3e4f'; c.font = '600 3.2px Helvetica, Arial, sans-serif'; c.textAlign = 'center';
      c.fillText('FM / AM Radio', 17, 3.9); c.font = '1.8px Helvetica, Arial, sans-serif'; c.fillText('Almanac module', 17, 6.6); },
      0, TOP - 10.3, BACK - 0.06, Math.PI));
  } else {
    // a longer module: the same lower part, a bigger outside part above the device's top edge
    const outH = 34, outD = 21, outW = 70;
    const upper = new THREE.Mesh(rbox(outW, outH, outD, 3, 4), mat);
    upper.position.set(0, TOP + outH / 2 - 0.3, BACK + 10 - outD / 2 + 1.2); g.add(upper);
    const ant = new THREE.Mesh(new THREE.CylinderGeometry(2.4, 2.8, 42, 24), darkMat);
    ant.position.set(outW / 2 - 7, TOP + outH + 20, BACK + 10 - outD / 2 + 1.2); g.add(ant);
    const cap = new THREE.Mesh(new THREE.SphereGeometry(2.4, 20, 10), darkMat);
    cap.position.copy(ant.position).y += 21; g.add(cap);
    const sma = new THREE.Mesh(new THREE.CylinderGeometry(3.2, 3.2, 3, 6), metalMat);
    sma.position.set(outW / 2 - 7, TOP + outH + 0.5, ant.position.z); g.add(sma);
    g.add(decal(40, 14, (c) => { c.fillStyle = '#efeaf3'; c.fillRect(0, 0, 40, 14);
      c.fillStyle = '#3d2a52'; c.font = '600 3.4px Helvetica, Arial, sans-serif'; c.textAlign = 'center';
      c.fillText('LoRa Mesh', 20, 6); c.font = '2px Helvetica, Arial, sans-serif'; c.fillText('Almanac module', 20, 10); },
      -6, TOP + outH / 2, upper.position.z - outD / 2 - 0.06, Math.PI));
  }
  return g;
}
if (MODULE !== 'none') { const c = cartridge(MODULE); c.position.y = LIFT; scene.add(c); }
// the slot: an opening in the bay's bottom wall at the module board's height (the socket is behind it, on the
// slot board); the card's centre line 4.0 mm above our board (Samtec's 3.00 mm plus the 1.0 mm slot board)
{ const slit = new THREE.Mesh(box(27.5, 0.6, 2.4), darkMat);
  slit.position.set(0, TOP - BAY_H + 0.29, BAY_FLOOR - 4.0); scene.add(slit); }
// the click detent: a springy tab on each side wall of the bay, 5 mm above the bay's bottom (under the lip)
for (const sx of [-1, 1]) { const t = new THREE.Mesh(box(0.8, 2.0, 2.4), darkMat);
  t.position.set(sx * (BAY_W / 2 - 0.4), TOP - BAY_H + 5, BACK + 4.5); scene.add(t); }

// ---------- lights and camera ----------
scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8f96, 1.6));
const key = new THREE.DirectionalLight(0xffffff, 2.2); key.position.set(-60, 90, 140); scene.add(key);
const fill = new THREE.DirectionalLight(0xffffff, 1.0); fill.position.set(80, -40, -140); scene.add(fill);
const rim = new THREE.DirectionalLight(0xffffff, 0.8); rim.position.set(120, 60, -20); scene.add(rim);
const under = new THREE.DirectionalLight(0xffffff, 1.6); under.position.set(30, -160, 30); scene.add(under);
const over = new THREE.DirectionalLight(0xffffff, 0.8); over.position.set(-30, 160, -30); scene.add(over);

const aspect = innerWidth / innerHeight;
const extraTop = MODULE === 'long' ? 70 : LIFT ? LIFT + 6 : 0;
let cam;
const ortho = (halfH, cyc = 0) => { const c = new THREE.OrthographicCamera(-halfH * aspect, halfH * aspect, halfH + cyc, -halfH + cyc, 1, 2000); return c; };
const span = (H + extraTop) / 2 + 8, mid = extraTop / 2;
switch (VIEW) {
  case 'front': cam = ortho(span, mid); cam.position.set(0, 0, 500); break;
  case 'back': cam = ortho(span, mid); cam.position.set(0, 0, -500); break;
  case 'left': cam = ortho(span, mid); cam.position.set(-500, 0, 0); break;
  case 'right': cam = ortho(span, mid); cam.position.set(500, 0, 0); break;
  case 'top': cam = ortho(D / 2 + 14 + (MODULE === 'long' ? 8 : 0)); cam.position.set(0, 500, 0); cam.up.set(0, 0, -1); break;
  case 'bottom': cam = ortho(D / 2 + 14); cam.position.set(0, -500, 0); cam.up.set(0, 0, 1); break;
  case 'front34': cam = new THREE.PerspectiveCamera(24, aspect, 1, 3000); cam.position.set(170, 120, 330).multiplyScalar(MODULE === 'long' ? 1.3 : 1); break;
  case 'back34': cam = new THREE.PerspectiveCamera(24, aspect, 1, 3000); cam.position.set(-190, 140, -320).multiplyScalar(MODULE === 'long' ? 1.3 : LIFT ? 1.15 : 1); break;
}
if (VIEW === 'top' || VIEW === 'bottom') cam.lookAt(0, VIEW === 'top' ? 200 : -200, 0);
else cam.lookAt(0, VIEW.endsWith('34') ? extraTop / 2 : 0, 0);
if (!VIEW.endsWith('34') && VIEW !== 'top' && VIEW !== 'bottom') cam.lookAt(new THREE.Vector3(cam.position.x === 0 ? 0 : 0, 0, 0));
if (VIEW === 'front' || VIEW === 'back') { cam.position.y = 0; }
cam.updateProjectionMatrix();

function frame() { renderer.render(scene, cam); }
const wait = () => window.texReady ? (frame(), requestAnimationFrame(() => { frame(); window.done = true; })) : setTimeout(wait, 50);
wait();
