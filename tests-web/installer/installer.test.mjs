// Run: node --test site/install/test/
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createHash } from "node:crypto";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import * as I from "../../site/install/installer.js";

const here = dirname(fileURLToPath(import.meta.url));
const fx = (n) => new Uint8Array(readFileSync(join(here, "fixtures", n)));
const SIZES = { cyd: { bootloader: 17536, partitions: 3072, boot_app0: 8192, firmware: 1894464 },
                c3: { bootloader: 13248, partitions: 3072, boot_app0: 8192, firmware: 703360 } };

test("the real v0.6.0 release files pass the write plan for both boards", () => {
  for (const b of ["cyd", "c3"]) assert.equal(I.checkWritePlan(b, SIZES[b]).length, 4);
});

test("a file that reaches the wallet area is refused", () => {
  // a bootloader that grows past 0x9000 would wipe the CYD's PIN vault
  assert.throws(() => I.checkWritePlan("cyd", { ...SIZES.cyd, partitions: 0x1800 }), /nvs/);
  assert.throws(() => I.checkWritePlan("cyd", { ...SIZES.cyd, bootloader: 0x9000 }), /overlap|nvs/);
});

test("a firmware that is too big, or missing, is refused", () => {
  assert.throws(() => I.checkWritePlan("c3", { ...SIZES.c3, firmware: 0x300001 }), /slot/);
  assert.throws(() => I.checkWritePlan("c3", { ...SIZES.c3, firmware: 0 }), /missing/);
});

test("the real partition tables keep the wallet areas where the installer expects them", () => {
  assert.ok(I.checkPartitionTable("cyd", fx("cyd-partitions.bin")));
  assert.ok(I.checkPartitionTable("c3", fx("c3-partitions.bin")));
});

test("a partition table from the other board, or one that moves the wallet, is refused", () => {
  assert.throws(() => I.checkPartitionTable("cyd", fx("c3-partitions.bin")), /cache|moves|no "/);
  const t = fx("c3-partitions.bin").slice();
  const parts = I.parsePartitionTable(t);
  const i = parts.findIndex((p) => p.name === "vault");
  new DataView(t.buffer).setUint32(i * 32 + 4, 0x320000, true); // move the vault
  assert.throws(() => I.checkPartitionTable("c3", t), /moves/);
});

test("SHA256SUMS parsing and fingerprinting", async () => {
  const sums = I.parseSums(readFileSync(join(here, "fixtures", "SHA256SUMS"), "utf8"));
  assert.equal(sums.size >= 7, true);
  const want = sums.get("sigly-v0.6.0-cyd-partitions.bin");
  assert.equal(await I.sha256Hex(fx("cyd-partitions.bin")), want);
  assert.notEqual(await I.sha256Hex(new Uint8Array([1])), want);
});

test("protection: odd counter or secure download = protected; unreadable = unknown (never open)", () => {
  assert.equal(I.protectionState({ cryptCnt: 0 }), "open");
  assert.equal(I.protectionState({ cryptCnt: 1 }), "protected");
  assert.equal(I.protectionState({ cryptCnt: 2 }), "protected"); // one bit set, anywhere
  assert.equal(I.protectionState({ cryptCnt: 0, secureDownload: true }), "protected");
  assert.equal(I.protectionState({ cryptCnt: 7 }), "protected");
  assert.equal(I.protectionState({ cryptCnt: 3 }), "open"); // two bits set = even = off
  assert.equal(I.protectionState({ readFailed: true }), "unknown");
  assert.equal(I.protectionState({}), "unknown");
});

test("chip names: an ESP32-C3 is not a classic ESP32", () => {
  assert.ok(I.chipMatches("cyd", "ESP32-D0WD-V3 (revision v3.1)"));
  assert.ok(!I.chipMatches("cyd", "ESP32-C3 (QFN32) (revision v0.4)"));
  assert.ok(!I.chipMatches("cyd", "ESP32-S3"));
  assert.ok(I.chipMatches("c3", "ESP32-C3 (QFN32) (revision v0.4)"));
  assert.ok(!I.chipMatches("c3", "ESP32-D0WD-V3"));
});

test("wallet area: all 0xFF is empty, anything else is not", () => {
  assert.equal(I.walletAreaState(new Uint8Array(16).fill(0xff)), "empty");
  const a = new Uint8Array(16).fill(0xff); a[9] = 0;
  assert.equal(I.walletAreaState(a), "notEmpty");
});

test("filesFor needs every file for the board", () => {
  const f = (k) => ({ name: k, sha256: "a".repeat(64) });
  const m = { boards: { c3: { bootloader: f("a"), partitions: f("b"), boot_app0: f("c"), firmware: f("d") }, cyd: { firmware: f("d") } } };
  assert.ok(I.filesFor(m, "c3"));
  assert.equal(I.filesFor(m, "cyd"), null);
  assert.equal(I.filesFor(null, "c3"), null);
});

test("the vendored esptool-js is exactly the file we pinned", () => {
  const sha = createHash("sha256").update(readFileSync(join(here, "..", "..", "site", "install", "vendor", "esptool-js-0.8.0.js"))).digest("hex");
  assert.equal(sha, "63ad69922748e250fda9b1949609a96179c5bf6ede150988cfd5e6c3230bb852");
});
