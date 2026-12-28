// The installer page. It moves bytes and draws screens; every "is this safe?" decision is in
// installer.js (and tested). It never reads or asks for a PIN, passphrase or recovery words.
import { ESPLoader, Transport } from "./vendor/esptool-js-0.8.0.js";
import * as I from "./installer.js";

const $ = (id) => document.getElementById(id);
const SCREENS = ["s1", "s2", "s3", "s4", "s5", "sn", "sx", "sf"];
const quiet = { clean() {}, writeLine() {}, write() {} };
const ISSUES = "https://github.com/alexanxin/esp32-solana-signer/blob/main/docs/c3.md";

let board = "cyd";
let loader = null, transport = null;
let release = null;   // { version, files: {bootloader: Uint8Array...}, sums: {...} }
let busy = false;

function show(id) {
  for (const s of SCREENS) $(s).hidden = s !== id;
  const h = $("h-" + id);
  if (h) h.focus({ preventScroll: true });
  window.scrollTo(0, 0);
}

function stop(title, text, cardHtml) {
  $("h-sx").textContent = title;
  $("x-text").textContent = text;
  $("x-card").innerHTML = cardHtml || "";
  $("x-card").hidden = !cardHtml;
  show("sx");
}

async function closePort() {
  try { if (transport) await transport.disconnect(); } catch (_) {}
  loader = transport = null;
}

// ---- release files ---------------------------------------------------------------------
async function getBytes(url) {
  const r = await fetch(url, { cache: "no-cache" });
  if (!r.ok) throw new Error(`could not download ${url} (${r.status})`);
  return new Uint8Array(await r.arrayBuffer());
}

async function loadRelease() {
  let manifest;
  try { manifest = await (await fetch("../firmware/manifest.json", { cache: "no-cache" })).json(); }
  catch (_) { throw new Error("NO_RELEASE"); }
  const m = I.filesFor(manifest, board);
  if (!m) throw new Error("NO_RELEASE");
  const base = `../firmware/${manifest.tag}/`;
  const files = {}, rows = [];
  for (const f of I.BOARDS[board].files) {
    const bytes = await getBytes(base + m[f.key].name);
    const got = await I.sha256Hex(bytes);
    if (got !== m[f.key].sha256) throw new Error(`The file ${m[f.key].name} does not match its fingerprint. Nothing was written.`);
    files[f.key] = bytes;
    rows.push(`${got}  ${m[f.key].name}`);
  }
  const sizes = Object.fromEntries(Object.entries(files).map(([k, v]) => [k, v.length]));
  I.checkWritePlan(board, sizes);
  I.checkPartitionTable(board, files.partitions);
  return { version: manifest.version || manifest.tag, files, rows };
}

// ---- board checks ----------------------------------------------------------------------
async function readProtection() {
  try {
    if (board === "c3") {
      const info = await loader.getSecurityInfo();
      return I.protectionState({ cryptCnt: info.flashCryptCnt, secureDownload: !!(info.parsedFlags && info.parsedFlags.SECURE_DOWNLOAD_ENABLE) });
    }
    // Classic ESP32: FLASH_CRYPT_CNT = eFuse block 0, word 0, bits 20..26.
    const w0 = await loader.readReg(0x3ff5a000);
    return I.protectionState({ cryptCnt: (w0 >>> 20) & 0x7f });
  } catch (_) {
    return I.protectionState({ readFailed: true });
  }
}

async function connect() {
  if (busy) return;
  busy = true; $("err2").textContent = ""; $("connect").disabled = true;
  try {
    const port = await navigator.serial.requestPort();
    transport = new Transport(port, false);
    loader = new ESPLoader({ transport, baudrate: 460800, romBaudrate: 115200, terminal: quiet });
    await loader.main();
    const desc = await loader.chip.getChipDescription(loader);

    if (!I.chipMatches(board, desc)) {
      await closePort();
      stop("This is not the board you picked.", `The chip says "${desc}", but you chose ${I.BOARDS[board].name}. Go back and choose the other board.`);
      return;
    }
    const prot = await readProtection();
    if (prot !== "open") {
      await closePort();
      if (prot === "protected") {
        stop("This board is protected.", "This board has flash encryption switched on. A plain install would leave it unable to start.",
          '<h2>What to do</h2><p>Protected boards need an install that matches their own key. Turning protection on is a one-way step: it is done once, it cannot be undone, and updating afterwards needs the key you saved. If this is a board you protected on purpose, use <a href="' + ISSUES + '">the guide</a>. If it is a new board you just bought, tell us: it should not be protected.</p>');
      } else {
        stop("We could not check this board.", "The page could not read whether memory protection is on, so it will not risk writing.",
          "<h2>What to do</h2><p>Unplug the board, plug it in again (Sigly Mini: hold BOOT while plugging in) and try again. If it keeps happening, tell us which board you have.</p>");
      }
      return;
    }

    const w = I.BOARDS[board].wallet;
    let state = "unknown";
    try { state = I.walletAreaState(await loader.readFlash(w.at, w.size)); } catch (_) {}

    try { release = await loadRelease(); }
    catch (e) {
      await closePort();
      if (e.message === "NO_RELEASE") stop("No release is available here yet.", "There is no published firmware for this board on this page yet, so there is nothing to install.", `<h2>What to do</h2><p>You can still install by hand with the <a href="${ISSUES}">guide</a>.</p>`);
      else stop("The download did not check out.", e.message);
      return;
    }

    $("found").textContent = `${I.BOARDS[board].name} · ${desc.replace(/\s*\(.*$/, "")} · no memory protection · ` +
      (state === "empty" ? "wallet area is empty. A fresh install." : state === "notEmpty" ? "the wallet area is not empty. It may hold a wallet." : "could not read the wallet area.");
    $("walletLine").innerHTML = state === "notEmpty"
      ? "Your wallet area is <b>not</b> touched. It is <b>not empty</b>, so it may hold a wallet: this install is an update and keeps it."
      : "Your wallet area is <b>not</b> touched, ever, by this page.";
    $("ver").textContent = release.version;
    $("fp").textContent = release.rows.join("\n");
    $("fp").style.whiteSpace = "pre-wrap";
    $("ack").checked = false; $("install").disabled = true;
    show("s3");
  } catch (e) {
    await closePort();
    $("err2").textContent = e && e.name === "NotFoundError"
      ? "No board was chosen. Plug it in and try again."
      : "Could not talk to the board. Close any other program using it (Arduino, a serial monitor), check the cable, and try again.";
  } finally {
    busy = false; $("connect").disabled = false;
  }
}

// ---- writing ---------------------------------------------------------------------------
async function install() {
  if (busy) return;
  busy = true;
  try {
    const spec = I.BOARDS[board];
    const sizes = Object.fromEntries(Object.entries(release.files).map(([k, v]) => [k, v.length]));
    I.checkWritePlan(board, sizes);        // last look, right before writing
    show("s4");
    const fileArray = spec.files.map((f) => ({ data: release.files[f.key], address: f.at }));
    const total = fileArray.reduce((n, f) => n + f.data.length, 0);
    const done = new Array(fileArray.length).fill(0);
    await loader.writeFlash({
      fileArray, flashMode: "keep", flashFreq: "keep", flashSize: "keep", eraseAll: false, compress: true,
      reportProgress: (i, written, tot) => {
        done[i] = (written / tot) * fileArray[i].data.length;
        const pct = Math.min(100, Math.round((done.reduce((a, b) => a + b, 0) / total) * 100));
        $("pfill").style.width = pct + "%"; $("pbar").setAttribute("aria-valuenow", pct);
        $("plabel").textContent = `${spec.files[i].key} · ${pct}%`;
      },
    });
    $("plabel").textContent = "checking what was written";
    try { await loader.after("hard_reset"); } catch (_) {}
    await closePort();
    $("nextSteps").innerHTML = board === "cyd"
      ? "<li><i>1</i><span>Unplug the board and plug it in again.</span></li><li><i>2</i><span><b>Sigly:</b> the device screen asks you to choose a PIN and shows 24 recovery words. Everything happens on the device. Write the words on paper.</span></li>"
      : `<li><i>1</i><span>Unplug the board and plug it in again <b>without touching BOOT</b>. The BOOT button you held earlier only starts the installing mode. Without it the board starts Sigly, and the setup page can talk to it.</span></li><li><i>2</i><span><b>Sigly Mini</b> has no screen, so it works differently: open the <a href="../mini/setup/">Mini setup page</a>. You type a passphrase (8 or more characters) and the 24 recovery words appear once on that computer screen. Write them on paper. They pass through this computer, so use your own.</span></li>`;
    show("s5");
  } catch (e) {
    await closePort();
    const msg = String((e && e.message) || e);
    const unplugged = /disconnect|lost|closed|device has been lost|NetworkError/i.test(msg);
    $("f-title").textContent = unplugged ? "The cable came out" : "The write stopped";
    $("f-text").textContent = unplugged
      ? "The board stopped answering. It may not start right now. That is fine: it can be installed again."
      : msg.slice(0, 200) + " The board may not start right now. That is fine: it can be installed again.";
    show("sf");
  } finally { busy = false; }
}

// ---- wiring ----------------------------------------------------------------------------
document.querySelectorAll(".opt").forEach((b) => b.addEventListener("click", () => {
  board = b.dataset.board;
  document.querySelectorAll(".opt").forEach((o) => o.setAttribute("aria-checked", String(o === b)));
}));
$("go1").onclick = () => { $("miniHint").hidden = board !== "c3"; show("s2"); };
$("back2").onclick = () => show("s1");
$("connect").onclick = connect;
$("ack").onchange = () => { $("install").disabled = !$("ack").checked; };
$("install").onclick = install;
$("back3").onclick = async () => { await closePort(); show("s1"); };
$("x-back").onclick = () => show("s1");
$("again").onclick = () => show("s1");

if (!("serial" in navigator)) show("sn"); else show("s1");
