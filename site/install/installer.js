// The installer's decisions, with no screen and no USB in them, so tests can run them on a
// computer. The page (index.html) only moves bytes and draws; every "is this safe?" lives here.
//
// Everyday picture: this file is the checklist a pilot reads before take-off. The page is
// the pilot's hands.

const KB = 1024;

// Where each file goes, and which parts of the flash are the owner's and must never be written.
// Numbers come from sigly_partitions.csv (CYD) and sigly_c3_partitions.csv (Mini).
export const BOARDS = {
  cyd: {
    name: "Sigly",
    chip: "ESP32",
    flashBytes: 4 * KB * KB,
    files: [
      { key: "bootloader", at: 0x1000 },
      { key: "partitions", at: 0x8000 },
      { key: "boot_app0", at: 0xe000 },
      { key: "firmware", at: 0x10000 },
    ],
    appMax: 0x300000,
    // Never written: the PIN vault + settings (nvs) and the Dashboard cache.
    keep: [
      { name: "nvs", at: 0x9000, size: 0x5000 },
      { name: "cache", at: 0x310000, size: 0x20000 },
    ],
    wallet: { at: 0x9000, size: 0x5000 },
  },
  c3: {
    name: "Sigly Mini",
    chip: "ESP32-C3",
    flashBytes: 4 * KB * KB,
    files: [
      { key: "bootloader", at: 0x0 },
      { key: "partitions", at: 0x8000 },
      { key: "boot_app0", at: 0xe000 },
      { key: "firmware", at: 0x10000 },
    ],
    appMax: 0x300000,
    keep: [
      { name: "nvs", at: 0x9000, size: 0x5000 },
      { name: "vault", at: 0x310000, size: 0x2000 },
    ],
    wallet: { at: 0x310000, size: 0x2000 },
  },
};

const overlaps = (a0, a1, b0, b1) => a0 < b1 && b0 < a1;

// Throws if writing these files could touch the owner's wallet area or run off the flash.
// `sizes` = { bootloader: n, partitions: n, boot_app0: n, firmware: n } in bytes.
export function checkWritePlan(boardId, sizes) {
  const b = BOARDS[boardId];
  if (!b) throw new Error("unknown board");
  const spans = [];
  for (const f of b.files) {
    const n = sizes[f.key];
    if (!Number.isInteger(n) || n <= 0) throw new Error(`missing file: ${f.key}`);
    if (f.key === "firmware" && n > b.appMax) throw new Error("firmware is bigger than its slot");
    if (f.at + n > b.flashBytes) throw new Error(`${f.key} does not fit in the flash`);
    for (const k of b.keep) {
      if (overlaps(f.at, f.at + n, k.at, k.at + k.size)) {
        throw new Error(`${f.key} would overwrite the ${k.name} area (your wallet)`);
      }
    }
    spans.push([f.at, f.at + n, f.key]);
  }
  spans.sort((x, y) => x[0] - y[0]);
  for (let i = 1; i < spans.length; i++) {
    if (spans[i][0] < spans[i - 1][1]) throw new Error(`${spans[i - 1][2]} overlaps ${spans[i][2]}`);
  }
  return spans.map(([from, to, key]) => ({ key, from, to }));
}

// The partition table is a list of 32-byte entries (magic 0xAA50, type, subtype, offset,
// size, 16-byte name). A release is refused if its table moves the wallet areas.
export function parsePartitionTable(bytes) {
  const out = [];
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  for (let o = 0; o + 32 <= bytes.length; o += 32) {
    if (dv.getUint16(o, true) !== 0x50aa) break; // 0xAA 0x50 in file order; ends at the MD5 / blank entry
    let name = "";
    for (let i = 0; i < 16 && bytes[o + 12 + i]; i++) name += String.fromCharCode(bytes[o + 12 + i]);
    out.push({ name, type: bytes[o + 2], subtype: bytes[o + 3], at: dv.getUint32(o + 4, true), size: dv.getUint32(o + 8, true) });
  }
  return out;
}

export function checkPartitionTable(boardId, bytes) {
  const table = parsePartitionTable(bytes);
  for (const k of BOARDS[boardId].keep) {
    const p = table.find((e) => e.name === k.name);
    if (!p) throw new Error(`this release has no "${k.name}" area, so it would orphan your wallet`);
    if (p.at !== k.at || p.size !== k.size) throw new Error(`this release moves the "${k.name}" area`);
  }
  return true;
}

// "SHA256SUMS" lines look like: <64 hex>  <file name>
export function parseSums(text) {
  const map = new Map();
  for (const line of text.split(/\r?\n/)) {
    const m = /^([0-9a-f]{64})\s+\*?(\S+)$/i.exec(line.trim());
    if (m) map.set(m[2], m[1].toLowerCase());
  }
  return map;
}

export async function sha256Hex(bytes) {
  const d = await globalThis.crypto.subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(d)].map((x) => x.toString(16).padStart(2, "0")).join("");
}

// Is the board protected in a way a plain install would break?
//   cryptCnt: flash-encryption counter (an odd count of set bits = encryption on)
//   secureDownload: the chip's Secure Download Mode flag
//   readFailed: we could not read the status
// Fail closed: if we do not know, we do not write.
export function protectionState({ cryptCnt, secureDownload, readFailed }) {
  if (readFailed || cryptCnt === undefined || cryptCnt === null) return "unknown";
  const ones = [...Number(cryptCnt).toString(2)].filter((c) => c === "1").length;
  if (ones % 2 === 1 || secureDownload) return "protected";
  return "open";
}

export function chipMatches(boardId, chipDescription) {
  const want = BOARDS[boardId].chip;
  // "ESP32-C3 (QFN32)..." must not satisfy "ESP32", and "ESP32-D0WD..." must.
  if (want === "ESP32") return /^ESP32(?!-[CSHP]\d)/.test(chipDescription);
  return chipDescription.startsWith(want);
}

export function walletAreaState(bytes) {
  return bytes.every((x) => x === 0xff) ? "empty" : "notEmpty";
}

// Which files this release offers for a board: { bootloader: {name, sha256, size}, ... } or null.
export function filesFor(manifest, boardId) {
  const m = manifest && manifest.boards && manifest.boards[boardId];
  if (!m) return null;
  for (const f of BOARDS[boardId].files) if (!m[f.key] || !m[f.key].name || !m[f.key].sha256) return null;
  return m;
}
