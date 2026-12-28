// Sigly 3D device. Loaded after the page is readable; the SVG device stays as the fallback.
// Blender made the shape (assets/3d/sigly.glb). This file only does light, camera and motion.
import {
  WebGLRenderer, Scene, PerspectiveCamera, Group, Color, CanvasTexture, SRGBColorSpace,
  ACESFilmicToneMapping, DirectionalLight, PointLight, PMREMGenerator, MeshPhysicalMaterial,
  MeshBasicMaterial, Mesh, BufferAttribute, WebGLRenderTarget, HalfFloatType, OrthographicCamera, ShaderMaterial, Vector2, LinearFilter, LinearMipmapLinearFilter, PlaneGeometry, RingGeometry, AdditiveBlending, DoubleSide, MathUtils
} from "three";
import { TURN, thetaAt, centre } from "./turn.js";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";

const HOLD_MS = 1500;
// On a phone the screen says "hold to sign" and the rest is left to be found; the answers to a press still show.
const HINT = matchMedia("(max-width: 719px)").matches ? "" : matchMedia("(pointer: coarse)").matches ? "Touch and hold the device" : "Press and hold the device";
// Motion values come from the transitions-dev scale: text swap 150 ms / 4 px / 2 px blur, ease-in-out; success check 500 ms
// smooth-out with an 80 ms delay; error shake 6 px then 4 px overshoot over 80/80/60/60 ms; the invitation pulse is ours.
const SWAP_MS = 150, SWAP_Y = 4, CHECK_MS = 500, CHECK_DELAY = 80, SHAKE = [[0, 0], [80, 6], [160, -6], [220, 4], [280, 0]];
const PULSE_FIRST = 1800, PULSE_EVERY = 4800, PULSE_LEN = 1700, PULSES = 2, PULSE_WAIT = 10000;   // the invitation waits for the visitor to move, scroll or touch (or 10 s of stillness): no ripple while the page is still settling   // the invitation: a ripple on the screen until the first press
const easeIO = (t) => t * t * (3 - 2 * t);
function bezier(x1, y1, x2, y2) {   // CSS cubic-bezier(), so the canvas uses the same curve as the CSS tokens
  const cx = 3 * x1, bx = 3 * (x2 - x1) - cx, ax = 1 - cx - bx, cy = 3 * y1, by = 3 * (y2 - y1) - cy, ay = 1 - cy - by;
  return (x) => {
    let t = x;
    for (let i = 0; i < 6; i++) { const e = ((ax * t + bx) * t + cx) * t - x, d = (3 * ax * t + 2 * bx) * t + cx; if (Math.abs(e) < 1e-5 || !d) break; t -= e / d; }
    return ((ay * t + by) * t + cy) * t;
  };
}
const smoothOut = bezier(0.22, 1, 0.36, 1);
const U_MM = 1 / 20;   // model units per millimetre, as in the Blender scripts
const LIME = 0xa3e635;
const stage = document.querySelector("[data-stage]");
const device = document.querySelector("[data-device]");
const hint = stage && stage.querySelector(".stage__hint");
const reduce = matchMedia("(prefers-reduced-motion: reduce)");
const coarse = matchMedia("(pointer: coarse)");
// The caption under the device changes with the demo: it leaves upward with a blur, the new words come in from below.
let hintWant = null, hintBusy = false;
function setHint(text, signed) {
  if (!hint) return;
  hint.classList.toggle("is-signed", !!signed);
  if (hintWant === null) { hintWant = text; hint.textContent = text; return; }
  if (text === hintWant) return;
  hintWant = text;
  if (reduce.matches || !hint.textContent) { hint.textContent = text; return; }
  if (hintBusy) return;   // the swap in flight picks up the latest words when it lands
  hintBusy = true; hint.classList.add("t-text-swap", "is-exit");
  setTimeout(() => {
    hint.textContent = hintWant;
    hint.classList.remove("is-exit"); hint.classList.add("is-enter-start"); void hint.offsetHeight; hint.classList.remove("is-enter-start");
    hintBusy = false;
  }, SWAP_MS);
}

function webglOK() {
  try { const c = document.createElement("canvas"); return !!(c.getContext("webgl2") || c.getContext("webgl")); }
  catch (_) { return false; }
}

async function start() {
  if (!stage || !device || !webglOK()) return;

  // ---- renderer: one transparent canvas laid over the SVG, which stays underneath until we paint ----
  const canvas = document.createElement("canvas");
  canvas.className = "device__gl";
  canvas.setAttribute("aria-hidden", "true");
  const renderer = new WebGLRenderer({ canvas, antialias: true, alpha: true, powerPreference: "high-performance" });
  renderer.setClearColor(0x000000, 0);
  renderer.outputColorSpace = SRGBColorSpace;
  renderer.toneMapping = ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.05;

  const scene = new Scene();
  const pmrem = new PMREMGenerator(renderer);
  // A tiny photo studio that only exists to be reflected: one long soft-box, one thin warm strip, one weak cool fill.
  // The glass and the metal frame show these as streaks that slide across as the device turns.
  const studio = new Scene(); studio.background = new Color(0x030405);
  function strip(w, h, rgb, k, x, y, z) {
    const m = new Mesh(new PlaneGeometry(w, h), new MeshBasicMaterial({ color: new Color(...rgb).multiplyScalar(k), side: DoubleSide, toneMapped: false }));
    m.position.set(x, y, z); m.lookAt(0, 0, 0); studio.add(m);
  }
  strip(9, 1.6, [1, 1, 1], 7, -3.5, 4.5, 3.5);           // soft-box, upper left
  strip(0.7, 8, [1, 0.8, 0.6], 3, 6, 0.5, 2.5);        // warm edge strip, right
  strip(7, 0.9, [0.55, 0.7, 1], 0.8, 0, -5, 3);            // cool fill, below
  // the glass is flat and mirrors what sits about 55 degrees to the left at the resting angle: put the big light there, tilted, so it reads as a diagonal streak
  const key_ = new Mesh(new PlaneGeometry(1.1, 12), new MeshBasicMaterial({ color: new Color(1, 1, 1).multiplyScalar(2.0), side: DoubleSide, toneMapped: false }));
  key_.position.set(-5.75, 1.4, 2.55); key_.lookAt(0, 0, 0); key_.rotateZ(-0.45); studio.add(key_);
  scene.environment = pmrem.fromScene(studio, 0.02).texture;
  scene.environmentIntensity = 0.7;

  const camera = new PerspectiveCamera(24, 1, 2, 40);
  camera.position.set(0, 0, 18);

  const key = new DirectionalLight(0xf3e2d0, 1.6); key.position.set(-5, 4, 6); scene.add(key);
  const rim = new DirectionalLight(0xb9ccee, 1.0); rim.position.set(7, 2, -1.5); scene.add(rim);
  const glow = new PointLight(LIME, 0, 9, 1.6); glow.position.set(-0.8, 1.9, 1.8); scene.add(glow);

  // a low side light that only comes up when the back is showing, so the curve and the lettering read
  const backLight = new DirectionalLight(0xdfe8ff, 0); backLight.position.set(-4.5, 6.5, 2.4); scene.add(backLight);

  const fill = new DirectionalLight(0xf3e2d0, 0); fill.position.set(2, 1, 8); scene.add(fill);

  const rig = new Group(); scene.add(rig);

  // ---- the model ----
  const loader = new GLTFLoader();
  const gltf = await loader.loadAsync(new URL("./sigly.glb", import.meta.url).href);
  const model = gltf.scene; model.rotation.x = Math.PI / 2;   // Blender is Z-up: height ran along -Z, front along +Y
  rig.add(model);
  const part = {}; model.traverse((o) => { if (o.name) part[o.name] = o; });
  for (const m of [part.front, part.back]) if (m) m.material.envMapIntensity = 1.0;
  if (part.front) part.front.material.envMapIntensity = 1.7;

  // ---- the Mini: the same case language, shown where the Sigly was once the page reaches its section ----
  const miniRig = new Group(); miniRig.visible = false; scene.add(miniRig);
  const mini = {}, wide = matchMedia("(min-width: 1080px)");
  const loadMini = () => loader.loadAsync(new URL("./mini.glb", import.meta.url).href).then((g) => {
    const m2 = g.scene; m2.rotation.x = Math.PI / 2; m2.scale.setScalar(2.15); miniRig.add(m2);
    m2.traverse((o) => { if (o.name) mini[o.name] = o; });
    mini.led.material = new MeshBasicMaterial({ color: 0x1a2233 });
    mini.ring.material = new MeshBasicMaterial({ color: new Color(LIME) });
    mini.keyHome = mini.key.position.y; mini.ready = true; stage.classList.add("has-mini"); wake();
  }).catch(() => {});
  if (wide.matches) loadMini(); else wide.addEventListener("change", loadMini, { once: true });
  const HALF = Math.PI / 2;
  let theta = TURN.top;   // the running turn, see turn.js
  // Crossfade: both devices are edge-on at HALF and 3*HALF, so the swap happens there, as a short dissolve while they keep turning.
  const smooth = (a, b, x) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
  // The dissolve: each device is drawn on its own into an offscreen picture and the two pictures are blended, so a device
  // fades as one solid object (drawing it see-through would show its insides). Only used while the swap is under way.
  const rtOpts = { type: HalfFloatType, samples: 4, depthBuffer: true };
  let rtA = null, rtB = null;
  const blendMat = new ShaderMaterial({
    uniforms: { tA: { value: null }, tB: { value: null }, wA: { value: 1 }, wB: { value: 0 } },
    vertexShader: "varying vec2 vUv; void main(){ vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }",
    fragmentShader: "uniform sampler2D tA; uniform sampler2D tB; uniform float wA; uniform float wB; varying vec2 vUv;" +
      "void main(){ gl_FragColor = texture2D(tA, vUv) * wA + texture2D(tB, vUv) * wB;\n" +
      "#include <tonemapping_fragment>\n#include <colorspace_fragment>\n }",
    depthTest: false, depthWrite: false, transparent: false
  });
  const blendScene = new Scene(), blendQuad = new Mesh(new PlaneGeometry(2, 2), blendMat); blendQuad.frustumCulled = false; blendScene.add(blendQuad);
  const blendCam = new OrthographicCamera(-1, 1, 1, -1, 0, 1);
  const bufSize = new Vector2();
  function renderFrame(aS, aM) {
    if (aS > 0.999 || aM > 0.999 || aS + aM < 0.001) { renderer.render(scene, camera); return; }
    renderer.getDrawingBufferSize(bufSize);
    if (!rtA) { rtA = new WebGLRenderTarget(bufSize.x, bufSize.y, rtOpts); rtB = new WebGLRenderTarget(bufSize.x, bufSize.y, rtOpts); }
    if (rtA.width !== bufSize.x || rtA.height !== bufSize.y) { rtA.setSize(bufSize.x, bufSize.y); rtB.setSize(bufSize.x, bufSize.y); }
    const bleedWas = bleed.visible;
    renderer.setRenderTarget(rtA); renderer.clear(); miniRig.visible = false; rig.visible = true; renderer.render(scene, camera);
    renderer.setRenderTarget(rtB); renderer.clear(); miniRig.visible = true; rig.visible = false; bleed.visible = false; renderer.render(scene, camera);
    renderer.setRenderTarget(null); rig.visible = true; bleed.visible = bleedWas;
    blendMat.uniforms.tA.value = rtA.texture; blendMat.uniforms.tB.value = rtB.texture;
    blendMat.uniforms.wA.value = aS; blendMat.uniforms.wB.value = aM;
    renderer.clear(); renderer.render(blendScene, blendCam);
  }
  const alphaSigly = () => !(mini.ready && wide.matches) ? 1 : theta < Math.PI ? 1 - smooth(HALF - 0.35, HALF + 0.35, theta) : smooth(3 * HALF - 0.35, 3 * HALF + 0.35, theta);
  const inMini = () => mini.ready && wide.matches && theta > HALF && theta < 3 * HALF;
  // In Mini mode a press is one click of BOOT, so it never reaches the page's hold-to-sign handlers.
  function pressMini(e) {
    if (!inMini()) return;
    if (e.type === "keydown" && !(e.key === " " || e.key === "Enter")) return;
    e.preventDefault(); e.stopPropagation();
    S.pressAt = performance.now(); S.waveT = 0; wake();
  }
  stage.addEventListener("pointerdown", pressMini, true);
  stage.addEventListener("keydown", pressMini, true);
  new MutationObserver(() => {
    const on = inMini();
    if (hint) setHint(on ? "One button: BOOT is your yes" : HINT);
    device.setAttribute("aria-label", on ? "Demo: Sigly Mini. Press the BOOT button. Nothing is sent."
      : "Demo: press and hold for 1.5 seconds to sign. Nothing is sent.");
    wake();
  }).observe(stage, { attributes: true, attributeFilter: ["class"] });

  // ---- the screen: drawn, not baked. Same shapes as the SVG device so both read the same ----
  const sc = document.createElement("canvas"); sc.width = 500; sc.height = 680;
  const ctx = sc.getContext("2d");
  const tex = new CanvasTexture(sc); tex.colorSpace = SRGBColorSpace; tex.flipY = false; tex.generateMipmaps = true; tex.minFilter = LinearMipmapLinearFilter; tex.magFilter = LinearFilter; tex.anisotropy = Math.min(4, renderer.capabilities.getMaxAnisotropy());
  const glyph = ["M145 150c-16 0-29 13-29 29v14", "M145 164c-9 0-15 7-15 15v18c0 6 3 11 8 14",
    "M145 178c0-2 2-4 4-4s4 2 4 4v20", "M160 186c0-1 6-1 6 2v16c0 8-6 14-14 14h-6"].map((d) => new Path2D(d));
  const check = new Path2D("M122 185l15 15 31-32");
  let shownKey = "";
  // ---- the screen follows the page: the real firmware screen for whatever is in the middle of the window ----
  const shots = [...document.querySelectorAll("[data-device-shot]")], images = new Map();
  const HOME_SHOT = { dataset: { deviceSrc: "assets/screens/card-7.webp", deviceShot: "0 0 480 640" }, getAttribute: () => null };
  function currentShot() {
    const c = innerHeight / 2;
    for (const tag of ["IMG", "SECTION"]) {   // a picture near the middle beats its section's default
      let best = null, near = innerHeight * 0.22;
      for (const el of shots) {
        if (el.tagName !== tag) continue;
        const r = el.getBoundingClientRect(), d = Math.max(0, r.top - c, c - r.bottom);
        if (r.width && d < near) { near = d; best = el; }
      }
      if (best) {
        // pairing block: Sigly asks only in step 2 (the firmware goes back to its home screen before and after)
        const seq = best.id === "pair" && document.querySelector("[data-pairseq]");
        if (seq && seq.dataset.step !== "2") return HOME_SHOT;
        return best;
      }
    }
    return null;
  }
  function shotImage(src) {
    let img = images.get(src);
    if (!img) { img = new Image(); img.onload = () => wake(); img.src = src; images.set(src, img); }
    return img.complete && img.naturalWidth ? img : null;
  }
  const prev = document.createElement("canvas");
  let shownFace = "", fadeFrom = 0;
  const lab = { cur: "hold to sign", prev: "", t0: -1e9 };
  function drawScreen(p, signed, want, now) {
    // the little words on the glass swap the same way as the caption: out upward, then in from below
    if (want !== lab.cur) { lab.prev = lab.cur; lab.cur = want; lab.t0 = reduce.matches ? -1e9 : now; }
    const lq = (now - lab.t0) / SWAP_MS, label = lq < 1 ? lab.prev : lab.cur;
    const labA = lq >= 2 ? 1 : lq < 1 ? 1 - easeIO(lq) : easeIO(lq - 1);
    const labY = lq >= 2 ? 0 : lq < 1 ? -SWAP_Y * easeIO(lq) : SWAP_Y * (1 - easeIO(lq - 1));
    // invitation: until the first press, a ripple leaves the ring every few seconds and the ring brightens with it
    const ps = now - Math.min(S.armAt, S.shownAt + PULSE_WAIT) - PULSE_FIRST, ph = ps < 0 || ps > PULSE_EVERY * (PULSES - 1) + PULSE_LEN || S.learned || reduce.matches || signed || p > 0.002 ? -1 : (ps % PULSE_EVERY) / PULSE_LEN;
    const pulse = ph >= 0 && ph < 1 ? ph : -1;
    // success: the check is drawn on after an 80 ms beat, over 500 ms, on the CSS smooth-out curve; the glyph melts away under it
    const sq = signed ? Math.min(1, Math.max(0, (now - S.signedAt - CHECK_DELAY) / CHECK_MS)) : 0, cp = reduce.matches && signed ? 1 : smoothOut(sq);
    // let go early: one shake (6 px, 4 px overshoot, 280 ms) and the ring track blushes red, then both settle
    const aq = (now - S.abortAt) / 280; let shake = 0;
    if (aq >= 0 && aq < 1 && !reduce.matches) for (let i = 1; i < SHAKE.length; i++) if (aq * 280 <= SHAKE[i][0]) { const [t0, x0] = SHAKE[i - 1], [t1, x1] = SHAKE[i]; shake = x0 + (x1 - x0) * smoothOut((aq * 280 - t0) / (t1 - t0)); break; }
    const blush = Math.max(0, 1 - (now - S.abortAt) / 700);
    const el = p > 0.002 || signed ? null : currentShot();   // the hold demo always wins
    const img = el && shotImage(el.dataset.deviceSrc || el.getAttribute("src"));
    const face = img ? img.src + el.dataset.deviceShot : "demo";
    if (face !== shownFace) {   // cross-fade from whatever is on the glass now
      if (shownFace) { prev.width = sc.width; prev.height = sc.height; prev.getContext("2d").drawImage(sc, 0, 0); fadeFrom = performance.now(); }
      shownFace = face;
    }
    const mix = fadeFrom ? Math.min(1, (performance.now() - fadeFrom) / 450) : 1;
    const k = p.toFixed(3) + signed + label + face + mix.toFixed(3) + pulse.toFixed(3) + cp.toFixed(3) + shake.toFixed(2) + blush.toFixed(2) + labA.toFixed(2);
    if (k === shownKey) return; shownKey = k;
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    const finish = () => {
      if (mix < 1) { ctx.setTransform(1, 0, 0, 1, 0, 0); ctx.globalAlpha = 1 - mix; ctx.drawImage(prev, 0, 0); ctx.globalAlpha = 1; idleFrames = 0; }
      else fadeFrom = 0;
      tex.needsUpdate = true;
    };
    if (img) { ctx.drawImage(img, ...el.dataset.deviceShot.split(" ").map(Number), 0, 0, 500, 680); finish(); return; }
    const g = ctx.createLinearGradient(0, 0, 500, 680);
    g.addColorStop(0, "#0d1014"); g.addColorStop(0.55, "#05060a"); g.addColorStop(1, "#0a0d12");
    ctx.fillStyle = g; ctx.fillRect(0, 0, 500, 680);
    ctx.setTransform(2.5, 0, 0, 2.5, -45 * 2.5, -48 * 2.5);   // SVG screen coordinates
    ctx.lineCap = "round"; ctx.lineJoin = "round";
    ctx.translate(shake, 0);
    ctx.lineWidth = 6; ctx.strokeStyle = blush > 0.01 ? `rgba(${163 + 92 * blush | 0},${230 - 140 * blush | 0},${53 + 24 * blush | 0},${0.16 + 0.34 * blush})` : `rgba(163,230,53,${0.16 + (pulse >= 0 ? 0.3 * Math.sin(Math.PI * pulse) : 0)})`;
    ctx.beginPath(); ctx.arc(145, 184, 63, 0, Math.PI * 2); ctx.stroke();
    if (pulse >= 0) {   // the ripple
      const e = smoothOut(pulse);
      ctx.lineWidth = 3; ctx.strokeStyle = `rgba(163,230,53,${0.5 * Math.pow(1 - pulse, 1.5)})`;
      ctx.beginPath(); ctx.arc(145, 184, 66 + 24 * e, 0, Math.PI * 2); ctx.stroke(); ctx.lineWidth = 6;
    }
    if (p > 0.002) {
      ctx.strokeStyle = "#a3e635"; ctx.beginPath();
      ctx.arc(145, 184, 63, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * p); ctx.stroke();
    }
    ctx.strokeStyle = "#a3e635";
    if (!signed || cp < 1) { ctx.globalAlpha = 0.9 * (signed ? 1 - Math.min(1, cp * 2.5) : 1); glyph.forEach((s) => { ctx.lineWidth = 4; ctx.stroke(s); }); ctx.globalAlpha = 1; }
    if (signed) {
      ctx.lineWidth = 7; ctx.globalAlpha = Math.min(1, cp * 3); ctx.setLineDash([66, 66]); ctx.lineDashOffset = 66 * (1 - cp);   // 66 = the check's path length
      ctx.stroke(check); ctx.setLineDash([]); ctx.globalAlpha = 1;
    }
    ctx.fillStyle = signed ? "#a3e635" : "#8a8f98"; ctx.font = '12px "Azeret Mono", ui-monospace, monospace';
    ctx.textAlign = "center"; ctx.globalAlpha = labA; ctx.fillText(label, 145, 290 + labY); ctx.globalAlpha = 1;
    finish();
  }
  const screen = part.screen;
  {   // glTF drops UVs when a material has no texture, so build them from the flat panel's own bounds
    const g = screen.geometry, pos = g.attributes.position;
    g.computeBoundingBox(); const b = g.boundingBox, uv = new Float32Array(pos.count * 2);
    for (let i = 0; i < pos.count; i++) {
      uv[i * 2] = (pos.getX(i) - b.min.x) / (b.max.x - b.min.x);
      uv[i * 2 + 1] = (pos.getZ(i) - b.min.z) / (b.max.z - b.min.z);   // top edge = min z = v 0
    }
    g.setAttribute("uv", new BufferAttribute(uv, 2));
  }
  // same gloss as the glass around it, so a reflection crosses bezel and screen as one surface
  screen.material = new MeshPhysicalMaterial({
    color: 0x000000, emissive: 0xffffff, emissiveMap: tex, emissiveIntensity: 1.15, roughness: 0.12, envMapIntensity: 0.1, specularIntensity: 0.22
  });
  const led = part.led, button = part.button;
  const ledBase = new Color(0xe8b583), limeC = new Color(LIME), redC = new Color(0xff5a4d);
  led.material = new MeshBasicMaterial({ color: ledBase.clone() });

  // the LED's light bleeding into the glass: a soft additive disc, colour and size follow the LED
  const gc = document.createElement("canvas"); gc.width = gc.height = 128;
  const gx = gc.getContext("2d"), gg = gx.createRadialGradient(64, 64, 0, 64, 64, 64);
  gg.addColorStop(0, "rgba(255,255,255,1)"); gg.addColorStop(0.35, "rgba(255,255,255,0.35)"); gg.addColorStop(1, "rgba(255,255,255,0)");
  gx.fillStyle = gg; gx.fillRect(0, 0, 128, 128);
  const bleed = new Mesh(new PlaneGeometry(1, 1), new MeshBasicMaterial({
    map: new CanvasTexture(gc), color: ledBase.clone(), transparent: true, opacity: 0.5, blending: AdditiveBlending, depthWrite: false, depthTest: false }));
  bleed.renderOrder = 5;
  led.geometry.computeBoundingBox();   // the pipe's depth lives in its vertices, not in its origin
  led.geometry.boundingBox.getCenter(bleed.position).add(led.position);
  bleed.position.y = led.geometry.boundingBox.max.y + led.position.y + 0.03; led.parent.add(bleed);   // model space: +Y is the front
  bleed.rotation.x = -Math.PI / 2;   // lies on the glass; the model group is rotated, so match its frame
  // shockwave when a signature lands
  const wave = new Mesh(new RingGeometry(0.98, 1, 64), new MeshBasicMaterial({
    color: LIME, transparent: true, opacity: 0, blending: AdditiveBlending, side: DoubleSide, depthWrite: false }));
  wave.position.set(0, 0.3, -0.4); scene.add(wave);

  let visible = true, raf = 0, last = performance.now(), idleFrames = 0, shown = false;
  // ---- state: the page's hold logic (main.js) flips classes; we read them, we don't duplicate the timer ----
  const S = { armAt: Infinity, learned: false, abortAt: -1e9, shownAt: 0, mix: 0, pressAt: -1e9, holding: false, signed: false, t0: 0, p: 0, signedAt: -1, flash: 0, waveT: 1, round: 0 };
  function readClasses(now) {
    const h = device.classList.contains("is-holding"), s = device.classList.contains("is-signed");
    if (h && !S.holding) S.t0 = now;
    if (s && !S.signed) { S.signedAt = now; S.flash = 1; S.waveT = 0; }
    if (!h && S.holding && !s && S.p > 0.02) S.abortAt = now;   // let go early: the screen shakes once
    S.holding = h; S.signed = s;
    if (device.classList.contains("has-pressed")) S.learned = true;
  }
  new MutationObserver(() => { readClasses(performance.now()); wake(); }).observe(device, { attributes: true, attributeFilter: ["class"] });

  // ---- pointer + scroll ----
  ["pointermove", "pointerdown", "wheel", "touchstart", "keydown", "scroll"].forEach((t) =>
    addEventListener(t, () => { if (S.armAt === Infinity) S.armAt = performance.now(); }, { passive: true, once: false }));
  const tgt = { x: 0, y: 0 }, cur = { x: 0, y: 0 };
  addEventListener("pointermove", (e) => {
    if (e.pointerType !== "mouse" || reduce.matches) return;
    tgt.x = e.clientX / innerWidth - 0.5; tgt.y = e.clientY / innerHeight - 0.5; wake();
  }, { passive: true });
  let scrollP = 0;
  function onScroll() {
    const max = document.documentElement.scrollHeight - innerHeight;
    scrollP = max > 0 ? MathUtils.clamp(scrollY / max, 0, 1) : 0; wake();
  }
  addEventListener("scroll", onScroll, { passive: true }); onScroll();

  // ---- beside "About the price of a sandwich" the pinned device turns round and shows the back of the case ----
  const backScene = document.querySelector("[data-device-back]");
  const showsBack = () => {
    if (!backScene || !wide.matches) return "";
    const r = backScene.getBoundingClientRect(), c = innerHeight / 2;
    return r.top < c && r.bottom > c ? "back" : "";
  };

  // ---- size ----
  function resize() {
    const r = device.getBoundingClientRect();
    const w = Math.max(160, r.width * 1.5), h = Math.max(240, r.height * 1.5);   // canvas bleeds 25% around the device
    renderer.setPixelRatio(Math.min(devicePixelRatio || 1, 2));
    renderer.setSize(w, h, false);
    camera.aspect = w / h; camera.updateProjectionMatrix();
  }
  new ResizeObserver(resize).observe(device); resize();

  // ---- loop, only while visible ----
  new IntersectionObserver((e) => { const was = visible; visible = e[0].isIntersecting; if (visible && !was && shown) S.shownAt = S.armAt = performance.now(); if (visible) wake(); }).observe(stage);   // coming back to the device: the invitation starts over (twice, then it rests)
  document.addEventListener("visibilitychange", () => { if (!document.hidden) wake(); });
  canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); stage.classList.remove("is-3d"); cancelAnimationFrame(raf); raf = 0; });
  function wake() { idleFrames = 0; if (!raf && visible && !document.hidden) { last = performance.now(); raf = requestAnimationFrame(frame); } }

  function frame(now) {
    raf = 0;
    const dt = Math.min((now - last) / 1000, 1 / 30); last = now;
    readClasses(now);

    // hold progress: fills while held, drains fast when let go early, stays full once signed
    if (S.signed) S.p = 1;
    else if (S.holding) S.p = Math.min(1, (now - S.t0) / HOLD_MS);
    else S.p = Math.max(0, S.p - dt * 3.2);
    drawScreen(S.p, S.signed, S.signed ? "signed" : S.holding ? "keep holding" : now - S.abortAt < 2200 ? "nothing signed" : "hold to sign", now);

    // pose
    cur.x += (tgt.x - cur.x) * Math.min(1, dt * 4); cur.y += (tgt.y - cur.y) * Math.min(1, dt * 4);
    const t = now / 1000, float = reduce.matches ? 0 : Math.sin(t * 0.9) * 0.05;
    const press = S.holding ? MathUtils.smoothstep(S.p, 0, 0.2) : 0;
    // the turn: one angle that only grows with the page (turn.js). Damped so it glides, never so it swings back.
    const want = thetaAt(centre(), reduce.matches);
    theta = reduce.matches ? want : theta + (want - theta) * Math.min(1, dt * 5);
    // pressing on the back turns it on round to the front, the same way (counter-clockwise)
    const onBack = showsBack(), pressing = S.holding || S.signed || S.p > 0;
    S.round += ((onBack && pressing ? TURN.qr - TURN.back : 0) - S.round) * (reduce.matches ? 1 : Math.min(1, dt * 5));
    const back = onBack && !pressing;
    if (hint && !inMini()) {   // from behind there is no screen to press: say what a press does
      const edge = !back && wide.matches && alphaSigly() > 0.6 && !S.holding && !S.signed && S.p === 0 && Math.abs(Math.cos(rig.rotation.y)) < 0.5;   // turned sideways: nothing to press yet
      setHint(back ? "Hold to turn it round" : edge ? "Keep scrolling" : S.signed ? "Signed. Nothing was sent." : S.holding ? "Keep holding…" : now - S.abortAt < 2200 ? "Let go early. Nothing signed." : HINT, S.signed && !back);
    }
    const sway = cur.x * 0.3 * (S.holding ? 0.2 : 1);
    const t2 = theta + S.round;
    const yaw = (wide.matches ? (t2 > 3 * HALF ? t2 - 2 * Math.PI : t2) : Math.min(t2, 0.6)) + sway;
    const pitch = 0.1 - cur.y * 0.35 + Math.sin(scrollP * 6.0) * 0.05;
    rig.rotation.y = yaw;
    if (location.hash === "#debug") document.documentElement.dataset.theta = theta.toFixed(4);
    rig.rotation.x += (pitch - rig.rotation.x) * (reduce.matches ? 1 : Math.min(1, dt * 5));
    rig.position.y = float - press * 0.0;
    rig.position.z += ((-press * 0.35) - rig.position.z) * Math.min(1, dt * 10);
    rig.scale.setScalar(1 - press * 0.012);

    // signal light: button + LED follow the hold, a flash on the signature decays by multiplication
    S.flash *= Math.pow(0.04, dt);
    const lit = S.signed ? 1 : S.holding ? S.p : 0;
    if (S.p > 0 && !S.holding && !S.signed) S.abort = 1;
    S.abort = (S.abort || 0) * Math.pow(0.03, dt);
    const breathe = reduce.matches ? 0.7 : 0.55 + 0.45 * Math.sin(now / 1000 * 1.6);
    const lvl = Math.max(lit, S.flash);
    led.material.color.copy(ledBase).multiplyScalar(0.35 + 0.65 * breathe).lerp(limeC, lvl).lerp(redC, Math.min(1, S.abort));
    bleed.material.color.copy(led.material.color);
    bleed.material.opacity = 0.55 + 0.35 * breathe * (1 - lvl) + lvl * 0.45 + S.abort * 0.3;
    bleed.scale.setScalar(0.85 + lvl * 0.7 + S.flash * 1.1);
    screen.material.emissiveIntensity = 1.15 + S.flash * 0.5;
    glow.intensity = 0;   // the LED bleed sprite does this job; a point light only left a pin-sharp highlight on the glass
    if (S.waveT < 1) {
      S.waveT = Math.min(1, S.waveT + dt / 0.9);
      const e = 1 - Math.pow(1 - S.waveT, 3);
      wave.scale.setScalar(1.15 + e * 0.95); wave.material.opacity = Math.pow(1 - S.waveT, 1.6) * 0.5;
    } else wave.material.opacity = 0;

    // swap: the Sigly is edge-on when the Mini takes over, and the Mini is edge-on when the Sigly returns (angles in turn.js)
    const aS = alphaSigly(), aM = mini.ready && wide.matches ? 1 - aS : 0;
    rig.visible = aS > 0.001; miniRig.visible = aM > 0.001;
    const since = now - S.pressAt;
    if (mini.ready) {
      miniRig.rotation.set(pitch * 1.2, theta - Math.PI + cur.x * 0.3, 0.06);
      miniRig.position.y = float; miniRig.scale.setScalar(1);
      mini.key.position.y = mini.keyHome - (since < 220 ? 0.7 * U_MM : 0);   // model space: +Y is the front
      const blink = since < 900 && Math.floor(since / 150) % 2 === 0;
      mini.led.material.color.setHex(blink ? 0x5b8cff : 0x1a2233);
      mini.ring.material.color.set(LIME).multiplyScalar(since < 900 ? 1.2 : reduce.matches ? 0.7 : 0.55 + 0.25 * Math.sin(now / 500));
    }
    const away = Math.max(0, -Math.cos(rig.rotation.y));   // 0 while the screen faces us, 1 from behind
    backLight.intensity = away * 9; fill.intensity = away * 1.1; if (part.back) part.back.material.envMapIntensity = 1 + away * 1.8; rim.intensity = 1.0 + away * 1.0;
    bleed.visible = Math.cos(rig.rotation.y) > 0.25 && aS > 0.6;   // the glow ignores depth, so it must not shine through the back
    renderFrame(aS, aM);
    if (!shown) { shown = true; S.shownAt = now; device.appendChild(canvas); requestAnimationFrame(() => { stage.classList.add("is-3d"); document.documentElement.classList.remove("gl-wait", "hero-hold"); }); }

    const moving = Math.abs(theta - want) > 0.002 || Math.abs(S.round) > 0.002 || now - S.pressAt < 1000 || S.holding || S.flash > 0.01 || S.waveT < 1 || S.p > 0 && !S.signed ||
      Math.abs(tgt.x - cur.x) > 0.002 || Math.abs(tgt.y - cur.y) > 0.002 ||
      Math.abs(yaw - rig.rotation.y) > 0.002 || Math.abs(pitch - rig.rotation.x) > 0.002;
    if (moving || !reduce.matches) idleFrames = 0; else idleFrames++;
    if (visible && !document.hidden && idleFrames < 3) raf = requestAnimationFrame(frame);
  }
  if (document.fonts && document.fonts.load) document.fonts.load('12px "Azeret Mono"').then(() => { shownKey = ""; wake(); });
  wake();
}

start().catch((err) => { console.warn("Sigly 3D device not available, keeping the flat one.", err); });
