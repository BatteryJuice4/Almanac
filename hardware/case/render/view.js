// The Rev 1 test case, rendered from case.py's glTF exports (models/). Coordinates as case.py: mm, X right, Y up,
// Z from the back face (0) to the front (18). ?view=front|back|front34|back34|bottom|top|left|right|exploded|inside
//  &cart=1 (a flush cartridge) &stand=1 (show the stand-ins: board, battery, speakers...) &hide=door,board (leave out)
//  &only=door,coil (draw only these)
import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
const P = new URLSearchParams(location.search);
const VIEW = P.get('view') || 'front', CART = P.get('cart') === '1', STAND = P.get('stand') === '1';
const HIDE = (P.get('hide') || '').split(','), ONLY = P.get('only') ? P.get('only').split(',') : null;
const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setSize(innerWidth, innerHeight); renderer.outputColorSpace = THREE.SRGBColorSpace;
renderer.toneMapping = THREE.ACESFilmicToneMapping; renderer.toneMappingExposure = 1.0;
document.body.appendChild(renderer.domElement);
const scene = new THREE.Scene(); scene.background = new THREE.Color(0xeceae6);
scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8f96, 1.6));
const key = new THREE.DirectionalLight(0xffffff, 2.2); key.position.set(120, 160, 260); scene.add(key);
const fill = new THREE.DirectionalLight(0xffffff, 1.0); fill.position.set(-160, -60, -200); scene.add(fill);
const root = new THREE.Group(); root.rotation.x = Math.PI / 2; root.scale.setScalar(1000); scene.add(root);
const M = (c, r = 0.55, m = 0.0) => new THREE.MeshStandardMaterial({ color: c, roughness: r, metalness: m });
const mats = { front: M(0x8d9196), back: M(0x8d9196), door: M(0x83878c), key: M(0x2a2d31, 0.45), power: M(0x6a2025, 0.45),
  board: M(0x1f5130, 0.6), 'panel+touch': M(0xc9ccc2, 0.3), battery: M(0x3a3f47), coil: M(0xb87333, 0.4, 0.6),
  speaker1: M(0x222222), speaker2: M(0x222222), 'usb-c': M(0xb8bcc2, 0.3, 0.9), jack: M(0x111111), slot: M(0x202020),
  cartridge: M(0x2f5d73, 0.5), switch: M(0x444444), 'coil tab': M(0x2a6b3a, 0.6), springs1: M(0xd4af37, 0.3, 0.9),
  springs2: M(0xd4af37, 0.3, 0.9), wheel: M(0x1a1a1a, 0.5), loopstick: M(0x6b4a2b, 0.6), irda: M(0x151515, 0.3),
  'ir receiver': M(0x151515, 0.3) };
const EXPLODE = { front: [0, 0, 26], key: [0, 0, 44], back: [0, 0, -14], door: [0, 0, -34], 'panel+touch': [0, 0, 12] };
const names = await (await fetch('models/parts.json')).json();
const loader = new GLTFLoader();
const stand = ['board', 'panel+touch', 'battery', 'coil', 'speaker1', 'speaker2', 'usb-c', 'jack', 'slot', 'switch1', 'switch2', 'switch3', 'switch4',
  'coil tab', 'springs1', 'springs2', 'wheel', 'loopstick', 'irda', 'ir receiver'];
for (const n of names) {
  const isStand = stand.includes(n);
  if (n === 'cartridge' && !CART) continue;
  if (HIDE.includes(n) || (ONLY && !ONLY.includes(n))) continue;
  if (isStand && !(STAND || ONLY || VIEW === 'exploded' || VIEW === 'inside' || n === 'panel+touch' || n === 'usb-c' || n === 'jack')) continue;
  if (VIEW === 'inside' && (n === 'front' || n.startsWith('key'))) continue;
  const g = (await loader.loadAsync(`models/${n}.glb`)).scene;
  const kind = n.startsWith('key') ? (n === 'key7' ? 'power' : 'key') : n.startsWith('switch') ? 'switch' : n;
  const lines = [];
  g.traverse(o => { if (o.isMesh) { o.material = mats[kind] || M(0x999999);
    lines.push([o, new THREE.LineSegments(new THREE.EdgesGeometry(o.geometry, 28), new THREE.LineBasicMaterial({ color: 0x2b2e33, transparent: true, opacity: 0.55 }))]); } });
  for (const [o, l] of lines) o.add(l);
  if (VIEW === 'exploded') { const side = n === 'key5' || n === 'key6' || n === 'key7'; const e = side ? [26, 0, 0] : EXPLODE[kind] || [0, 0, 0]; g.position.set(e[0] / 1000, e[2] / 1000, -e[1] / 1000); }
  root.add(g);
}
// the screen: the simulator's launcher on the active area
if (!ONLY && !HIDE.includes('screen')) { const tex = new THREE.TextureLoader().load('screen.png'); tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 8;
  const s = new THREE.Mesh(new THREE.PlaneGeometry(67.2, 89.6), new THREE.MeshStandardMaterial({ map: tex, roughness: 0.4, color: 0xd8dacf }));
  s.position.set(38.6 + 3, 136 - 3 - 57.4, 11.6 + 2.2 + 1.64 + 1.0 + 0.02 + (VIEW === 'exploded' ? 12 : 0)); scene.add(s); }
const views = { front: [[43, 68, 400], [0, 1, 0]], back: [[43, 68, -400], [0, 1, 0]], bottom: [[43, -400, 9], [0, 0, 1]],
  top: [[43, 500, 9], [0, 0, -1]], left: [[-400, 68, 9], [0, 1, 0]], right: [[500, 68, 9], [0, 1, 0]],
  front34: [[230, -120, 300], [0, 1, 0]], back34: [[-190, 300, -260], [0, 1, 0]], exploded: [[260, -60, 260], [0, 1, 0]],
  inside: [[43, 40, 360], [0, 1, 0]] };
const [pos, up] = views[VIEW];
const cam = new THREE.OrthographicCamera(-1, 1, 1, -1, 1, 3000);
cam.position.set(...pos); cam.up.set(...up); cam.lookAt(43, 68, VIEW === 'exploded' ? 14 : 9);
const half = { front: 75, back: 75, inside: 75, bottom: 50, top: 50, left: 75, right: 75, front34: 95, back34: 95, exploded: 110 }[VIEW];
const a = innerWidth / innerHeight; cam.left = -half * a; cam.right = half * a; cam.top = half; cam.bottom = -half; cam.updateProjectionMatrix();
setTimeout(() => { renderer.render(scene, cam); window.done = true; }, 800);
