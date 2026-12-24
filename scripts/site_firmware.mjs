// Puts the newest PUBLISHED release's firmware next to the install page, and writes the list
// the page reads (site/firmware/manifest.json). Run by .github/workflows/pages.yml.
//
// Why copy the files instead of letting the page fetch them from GitHub: release downloads
// redirect to another host that does not allow other websites to read them (no CORS).
// Why this is safe: every file is checked against the release's own SHA256SUMS here, the page
// checks the same fingerprints again in the visitor's browser, and the release files are
// built by GitHub from the public code (see docs/check-a-release.md).
//
// Usage: node scripts/site_firmware.mjs   (needs the gh tool and GH_TOKEN)
import { execFileSync } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync, readdirSync } from "node:fs";
import { createHash } from "node:crypto";
import { parseSums } from "../site/install/installer.js";

const repo = process.env.GITHUB_REPOSITORY || "alexanxin/esp32-solana-signer";
const gh = (...a) => execFileSync("gh", a, { encoding: "utf8" });

const rel = JSON.parse(gh("api", `repos/${repo}/releases/latest`)); // latest = published, not draft/pre-release
const tag = rel.tag_name;
if (!/^v\d+\.\d+\.\d+$/.test(tag)) throw new Error(`odd tag name: ${tag}`);
const dir = `site/firmware/${tag}`;
mkdirSync(dir, { recursive: true });
// Download each asset through the REST API (works the same in Actions and on a laptop).
for (const a of rel.assets) {
  if (!/\.bin$|^SHA256SUMS$/.test(a.name)) continue;
  const bytes = execFileSync("gh", ["api", "-H", "Accept: application/octet-stream", `repos/${repo}/releases/assets/${a.id}`], { maxBuffer: 64 * 1024 * 1024 });
  writeFileSync(`${dir}/${a.name}`, bytes);
}

const sums = parseSums(readFileSync(`${dir}/SHA256SUMS`, "utf8"));
const have = new Set(readdirSync(dir));
const entry = (name) => {
  if (!have.has(name)) throw new Error(`release ${tag} has no ${name}`);
  const want = sums.get(name);
  const got = createHash("sha256").update(readFileSync(`${dir}/${name}`)).digest("hex");
  if (!want || want !== got) throw new Error(`${name} does not match SHA256SUMS`);
  return { name, sha256: got };
};
const boards = {};
for (const b of ["cyd", "c3"]) {
  boards[b] = {
    bootloader: entry(`sigly-${tag}-${b}-bootloader.bin`),
    partitions: entry(`sigly-${tag}-${b}-partitions.bin`),
    boot_app0: entry(`sigly-${tag}-boot_app0.bin`),
    firmware: entry(`sigly-${tag}-${b}-firmware.bin`),
  };
}
writeFileSync("site/firmware/manifest.json", JSON.stringify({ tag, version: tag, boards }, null, 2) + "\n");
console.log(`firmware ${tag} ready for the install page`);
