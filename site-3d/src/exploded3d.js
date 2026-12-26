// Sigly exploded view. Loaded only when the "Inside the case" section is near the screen.
// It reuses the same Blender model as the hero (assets/3d/sigly.glb) and slides its parts apart as the page scrolls.
// The battery is not in that model because it does not exist yet: it is drawn here as a dashed outline.
import {
  WebGLRenderer, Scene, PerspectiveCamera, Group, Color, CanvasTexture, SRGBColorSpace, ACESFilmicToneMapping,
  DirectionalLight, PMREMGenerator, MeshPhysicalMaterial, MeshBasicMaterial, Mesh, BufferAttribute, LinearFilter,
  PlaneGeometry, DoubleSide, MathUtils, EdgesGeometry, LineSegments, LineBasicMaterial, Line, BufferGeometry, Float32BufferAttribute, LineDashedMaterial, Vector3, Box3
} from "three";
import { TURN } from "./turn.js";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { RoundedBoxGeometry } from "three/examples/jsm/geometries/RoundedBoxGeometry.js";

const root = document.querySelector("[data-xv]");
const reduce = matchMedia("(prefers-reduced-motion: reduce)");
const wide = matchMedia("(min-width: 1080px)");

// Parts as a buyer names them. `off` is how far each one slides along the stack (model units, + is toward the front).
const PARTS = [
  { id: "front",   nodes: ["front", "led"],                                  off: 2.15 },
  { id: "board",   nodes: ["panel", "screen", "pcb", "usb", "sd", "switch"], off: 0.78 },
  { id: "battery", nodes: [],                                                off: -0.6 },
  { id: "back",    nodes: ["back"],                                          off: -1.85 },
  { id: "button",  nodes: ["button"],                                        off: -6.4, pad: -26 }
];
const POSE = { x: -0.92, y: 0.45 }, FILL = 0.94, FILL_CLOSED = 0.7;   // how far it tips back, how it turns, how much of the picture the stack fills
const ease = (t) => t * t * (3 - 2 * t);
const clamp01 = (t) => MathUtils.clamp(t, 0, 1);

function webglOK() {
  try { const c = document.createElement("canvas"); return !!(c.getContext("webgl2") || c.getContext("webgl")); }
  catch (_) { return false; }
}

async function start() {
  if (!root || !webglOK()) return;
  const holder = root.querySelector("[data-xv-canvas]");
  const svg = root.querySelector("[data-xv-lines]");
  const rows = [...root.querySelectorAll("[data-xv-part]")];
  const badges = [...root.querySelectorAll("[data-xv-badge]")];
  const caption = root.querySelector("[data-xv-caption]");
  const lines = rows.map(() => { const l = document.createElementNS("http://www.w3.org/2000/svg", "path"); svg.appendChild(l); return l; });

  const canvas = document.createElement("canvas");
  canvas.setAttribute("aria-hidden", "true");
  const renderer = new WebGLRenderer({ canvas, antialias: true, alpha: true, powerPreference: "high-performance" });
  renderer.setClearColor(0x000000, 0);
  renderer.outputColorSpace = SRGBColorSpace;
  renderer.toneMapping = ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.05;

  // the same little photo studio as the hero, so the glass and the case shine the same way
  const scene = new Scene();
  const pmrem = new PMREMGenerator(renderer);
  const studio = new Scene(); studio.background = new Color(0x030405);
  const strip = (w, h, rgb, k, x, y, z) => {
    const m = new Mesh(new PlaneGeometry(w, h), new MeshBasicMaterial({ color: new Color(...rgb).multiplyScalar(k), side: DoubleSide, toneMapped: false }));
    m.position.set(x, y, z); m.lookAt(0, 0, 0); studio.add(m);
  };
  strip(9, 1.6, [1, 1, 1], 7, -3.5, 4.5, 3.5);
  strip(0.7, 8, [1, 0.8, 0.6], 3, 6, 0.5, 2.5);
  strip(7, 0.9, [0.55, 0.7, 1], 0.8, 0, -5, 3);
  scene.environment = pmrem.fromScene(studio, 0.02).texture;
  scene.environmentIntensity = 0.8;
  const key = new DirectionalLight(0xf3e2d0, 1.7); key.position.set(-5, 6, 6); scene.add(key);
  const rim = new DirectionalLight(0xb9ccee, 1.1); rim.position.set(7, 3, -2); scene.add(rim);
  const fillL = new DirectionalLight(0xdfe8ff, 1.5); fillL.position.set(-3, 8, 5); scene.add(fillL);
  const camera = new PerspectiveCamera(24, 1, 2, 60);
  const v = new Vector3();

  // turn group (the pose), model group (Blender's axes to the page's)
  const turn = new Group(); turn.rotation.order = "YXZ"; scene.add(turn);
  const gltf = await new GLTFLoader().loadAsync(new URL("./sigly.glb", import.meta.url).href);
  const model = gltf.scene; model.rotation.x = Math.PI / 2; turn.add(model);
  const node = {}; model.traverse((o) => { if (o.name) node[o.name] = o; });
  if (node.front) node.front.material.envMapIntensity = 1.7;
  if (node.back) node.back.material.envMapIntensity = 2.2;

  // the battery that is planned: a see-through slab with a dashed edge. Sizes and place come from the case design (30 x 35 x 5 mm).
  const u = 1 / 17.18;   // model units per millimetre
  const cell = new Group();
  const slab = new Mesh(new RoundedBoxGeometry(30 * u, 5 * u, 35 * u, 3, 0.9 * u),
    new MeshPhysicalMaterial({ color: 0x3a4a63, roughness: 0.45, metalness: 0.1, transparent: true, opacity: 0.38, depthWrite: false }));
  const edge = new LineSegments(new EdgesGeometry(new RoundedBoxGeometry(30 * u, 5 * u, 35 * u, 1, 0.01), 20),
    new LineDashedMaterial({ color: 0xa3e635, dashSize: 0.09, gapSize: 0.07, transparent: true, opacity: 0.85 }));
  edge.computeLineDistances();
  cell.add(slab, edge); cell.position.set(-2.55 * u, -0.335, 0.588); model.add(cell);
  node.battery = cell;

  // the real firmware screen on the glass
  const sc = document.createElement("canvas"); sc.width = 500; sc.height = 680;
  const tex = new CanvasTexture(sc); tex.colorSpace = SRGBColorSpace; tex.flipY = false; tex.generateMipmaps = false;
  tex.minFilter = tex.magFilter = LinearFilter;
  const sx = sc.getContext("2d"); sx.fillStyle = "#05060a"; sx.fillRect(0, 0, 500, 680);
  const shot = new Image();
  shot.onload = () => { sx.drawImage(shot, 20, 10, 480, 640, 0, 0, 500, 680); tex.needsUpdate = true; draw(true); };
  shot.src = new URL("../screens/dashboard.png", import.meta.url).href;
  const screen = node.screen;
  {
    const g = screen.geometry, pos = g.attributes.position; g.computeBoundingBox();
    const b = g.boundingBox, uv = new Float32Array(pos.count * 2);
    for (let i = 0; i < pos.count; i++) {
      uv[i * 2] = (pos.getX(i) - b.min.x) / (b.max.x - b.min.x);
      uv[i * 2 + 1] = (pos.getZ(i) - b.min.z) / (b.max.z - b.min.z);
    }
    g.setAttribute("uv", new BufferAttribute(uv, 2));
  }
  screen.material = new MeshPhysicalMaterial({ color: 0x000000, emissive: 0xffffff, emissiveMap: tex, emissiveIntensity: 1.1, roughness: 0.05, envMapIntensity: 0.9 });
  if (node.led) node.led.material = new MeshBasicMaterial({ color: 0xe8b583 });

  // The BOOT button is on the outside of the back shell, so from the front the shell hides it. While it is in focus it is
  // also drawn as a lime outline on top, which is how a drawing shows a part that sits behind another.
  let xray = null;
  if (node.button) {
    xray = node.button.clone();
    // the real cap and pin, drawn as a lime solid with a bright edge so it reads as the button, not a blob
    xray.traverse((m) => { if (m.isMesh) {
      const g = m.geometry;
      m.material = new MeshBasicMaterial({ color: 0x5f7f1c, transparent: true, opacity: 0, depthTest: true, depthWrite: false }); m.renderOrder = 20;
      const ed = new LineSegments(new EdgesGeometry(g, 25), new LineBasicMaterial({ color: 0xd4ff7a, transparent: true, opacity: 0, depthTest: true, depthWrite: false }));
      ed.renderOrder = 21; m.add(ed);
    } });
    node.button.parent.add(xray);
  }
  // a dashed guide from where the button sits on the case back to where it has been drawn, so it is clear where it belongs
  let guide = null;
  if (node.button) {
    const g = new BufferGeometry(); g.setAttribute("position", new Float32BufferAttribute(6, 3));
    guide = new Line(g, new LineDashedMaterial({ color: 0xa3e635, dashSize: 0.06, gapSize: 0.06, transparent: true, opacity: 0, depthTest: false, depthWrite: false }));
    guide.renderOrder = 19; guide.frustumCulled = false; node.button.parent.add(guide);
  }
  if (location.hash === "#debug") window.__xv = { node, model, PARTS };
  // each part keeps its home place; the scroll only moves it along the stack
  for (const p of PARTS) {
    p.objs = p.nodes.map((n) => node[n]).filter(Boolean);
    if (p.id === "button" && xray) p.objs.push(xray);
    if (p.id === "battery") p.objs = [cell];
    p.home = p.objs.map((o) => o.position.y);
    // where its label points: the middle of its right-hand edge, in the model's own axes
    const lo = new Vector3(Infinity, Infinity, Infinity), hi = new Vector3(-Infinity, -Infinity, -Infinity);
    const toModel = model.matrixWorld.clone().invert();
    for (const o of p.objs) {
      o.updateWorldMatrix(true, true);
      o.traverse((m) => {
        if (!m.geometry) return;
        m.geometry.computeBoundingBox();
        const bb = m.geometry.boundingBox.clone().applyMatrix4(toModel.clone().multiply(m.matrixWorld));
        lo.min(bb.min); hi.max(bb.max);
      });
    }
    p.anchor = new Vector3(lo.x, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2);   // the edge facing the list, which is on the left
  }

  // ---- leader line: only the part in focus gets one. It leaves the row's right end, runs a short way along the gutter,
  // then straight across to the number on the part. Nothing else is drawn, so nothing can cross the words or each other.
  const ends = []; let xrayA = 0;
  function routeLines() {
    lines.forEach((l) => l.setAttribute("class", "xv__line"));
    if (!wide.matches) return;
    const i = ends.findIndex((e) => e && e.on && e.shown);
    if (i < 0) return;
    const S = rowDots[i], E = ends[i];   // straight and dotted: every point of it is to the right of the list, so it never touches the words
    lines[i].setAttribute("d", "M" + (S.x + 6).toFixed(1) + " " + S.y.toFixed(1) + "L" + E.x.toFixed(1) + " " + E.y.toFixed(1));
    lines[i].setAttribute("class", "xv__line is-shown is-on");
  }

  // ---- size ----
  let W = 0, H = 0, pinRect = null, rowDots = [];
  function measure() {
    const r = holder.getBoundingClientRect(); W = Math.max(160, r.width); H = Math.max(200, r.height);
    renderer.setPixelRatio(Math.min(devicePixelRatio || 1, matchMedia("(pointer: coarse)").matches ? 1.5 : 2));
    renderer.setSize(W, H, false); camera.aspect = W / H;
    fit();
    pinRect = svg.getBoundingClientRect();
    rowDots = rows.map((row) => {
      const r = row.getBoundingClientRect();   // the line leaves from where the row ends, so it never crosses the words
      return { x: r.right - pinRect.left + 4, y: r.top + r.height / 2 - pinRect.top };
    });
    draw(true);
  }
  holder.appendChild(canvas);

  // ---- scroll in, pose out ----
  let target = 0, cur = 0, raf = 0, last = performance.now(), live = true;
  const still = () => reduce.matches;
  function scrollP() {
    if (still()) return 1;
    const t = root.querySelector("[data-xv-track]").getBoundingClientRect();
    const span = t.height - innerHeight;
    return span > 0 ? clamp01(-t.top / span) : 1;
  }
    const tourOf = (p) => still() ? -1 : (p < 0.58 ? -1 : Math.min(PARTS.length - 1, Math.floor(clamp01((p - 0.58) / 0.4) * PARTS.length)));
  function pose(p) {
    const open = ease(clamp01((p - 0.06) / 0.46));                 // 0.06..0.52 the parts slide apart
    const lay = ease(clamp01(p / 0.4));                            // the device tips back while that starts
    PARTS.forEach((part, i) => {
      const e = ease(clamp01(open * 1.18 - i * 0.045));
      part.e = e;
      part.objs.forEach((o, k) => { o.position.y = part.home[k] + part.off * e; });
    });
    if (guide) {
      const b = node.button, a = guide.geometry.attributes.position, y0 = PARTS[4].home[0] + PARTS[3].off * PARTS[3].e;   // where the button's hole is: it rides with the back shell
      a.setXYZ(0, b.position.x, y0, b.position.z); a.setXYZ(1, b.position.x, b.position.y, b.position.z); a.needsUpdate = true; guide.computeLineDistances();
    }
    turn.rotation.x = MathUtils.lerp(0.04, POSE.x, lay);
    // counter-clockwise only: start where the page's turn is, settle into the pose, then keep turning slowly to where the page picks up
    turn.rotation.y = still() ? POSE.y : MathUtils.lerp(TURN.expStart, POSE.y, lay) + (TURN.expEnd - POSE.y) * clamp01((p - 0.4) / 0.6);
    turn.rotation.z = 0;
    turn.updateMatrixWorld(true);
    return open;
  }
  // choose the camera so the stack fills the picture whatever its shape: once while closed (close up), once fully open (pulled back)
  const camClosed = new Vector3(), camOpen = new Vector3();
  function fitAt(p, fill, out) {
    pose(p);
    camera.position.set(0, 0, 18); camera.updateProjectionMatrix();
    const half = () => camera.position.z * Math.tan(MathUtils.degToRad(camera.fov) / 2);
    for (let n = 0; n < 4; n++) {
      camera.updateMatrixWorld(true);
      let x0 = 9, x1 = -9, y0 = 9, y1 = -9;
      for (const part of PARTS) for (const o of part.objs) {
        const bx = new Box3().setFromObject(o);
        for (let c = 0; c < 8; c++) {
          v.set(c & 1 ? bx.max.x : bx.min.x, c & 2 ? bx.max.y : bx.min.y, c & 4 ? bx.max.z : bx.min.z).project(camera);
          x0 = Math.min(x0, v.x); x1 = Math.max(x1, v.x); y0 = Math.min(y0, v.y); y1 = Math.max(y1, v.y);
        }
      }
      const k = Math.max((x1 - x0) / 2, (y1 - y0) / 2) / fill;
      camera.position.x += (x0 + x1) / 2 * half() * camera.aspect; camera.position.y += (y0 + y1) / 2 * half();
      camera.position.z = Math.max(6, camera.position.z * k);
      camera.updateProjectionMatrix();
    }
    out.copy(camera.position);
  }
  function fit() {
    // a tall picture (a phone) gets a steeper tip, so the stack runs up and down instead of across
    if (camera.aspect < 0.95) { POSE.x = -1.12; POSE.y = 0.38; } else { POSE.x = -0.92; POSE.y = 0.45; }
    fitAt(0, FILL_CLOSED, camClosed); fitAt(1, FILL, camOpen);
  }
  function draw(force) {
    const open = pose(cur);
    const p = cur;
    camera.position.lerpVectors(camClosed, camOpen, ease(clamp01((p - 0.02) / 0.5)));
    const tour = tourOf(p);
    renderer.render(scene, camera);

    const hostBox = holder.getBoundingClientRect(), pin = svg.getBoundingClientRect();   // the pin is sticky, so read it fresh
    PARTS.forEach((part, i) => {
      v.copy(part.anchor);
      v.y += part.off * part.e; model.localToWorld(v); v.project(camera);
      const x = (v.x * 0.5 + 0.5) * W, y = (-v.y * 0.5 + 0.5) * H;
      const px = x + (part.pad || 0) + hostBox.left - pin.left, py = y + hostBox.top - pin.top;   // pad: nudge a number off a small part so the part stays visible
      const shown = part.e > 0.55 || still();
      const on = i === tour;
      const b = badges[i];
      b.style.transform = "translate(" + px.toFixed(1) + "px," + py.toFixed(1) + "px) translate(-50%,-50%)";
      b.classList.toggle("is-shown", shown); b.classList.toggle("is-on", on);
      rows[i].classList.toggle("is-shown", shown); rows[i].classList.toggle("is-on", on);
      ends[i] = { x: px - 13, y: py, shown, on };
    });
    routeLines();
    if (xray) { const want = still() ? 0.5 : (tour === 4 ? 0.9 : 0); xrayA += (want - xrayA) * 0.25; xray.traverse((m) => { if (m.isMesh) m.material.opacity = xrayA * 0.8; if (m.isLineSegments) m.material.opacity = xrayA; }); if (guide) guide.material.opacity = tour === 4 || still() ? 0.9 : 0; }
    if (caption) {   // on a phone the one sentence for the part in focus lives here, so the list never changes height
      const text = tour >= 0 ? rows[tour].querySelector("p").textContent : "Keep scrolling to pull it apart.";
      if (caption.textContent !== text) caption.textContent = text;
    }
    root.classList.toggle("is-open", open > 0.5);
  }
  function frame(now) {
    raf = 0;
    const dt = Math.min((now - last) / 1000, 1 / 30); last = now;
    target = scrollP();
    cur = still() ? target : cur + (target - cur) * Math.min(1, dt * 7);
    if (Math.abs(target - cur) < 0.0004) cur = target;
    draw();
    if (live && cur !== target) raf = requestAnimationFrame(frame);
  }
  function wake() { if (!raf && live) { last = performance.now(); raf = requestAnimationFrame(frame); } }

  new IntersectionObserver((e) => { live = e[0].isIntersecting; if (live) { measure(); wake(); } }, { rootMargin: "20% 0px" }).observe(root);
  addEventListener("scroll", wake, { passive: true });
  new ResizeObserver(() => { measure(); wake(); }).observe(holder);
  reduce.addEventListener("change", () => { root.classList.toggle("is-still", reduce.matches); measure(); wake(); });
  canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); root.classList.remove("is-live"); live = false; });

  root.classList.toggle("is-still", reduce.matches);
  measure(); cur = target = scrollP(); draw(true);
  root.classList.add("is-live");
  wake();
}

start().catch((err) => { console.warn("Sigly exploded view not available, keeping the list.", err); });
