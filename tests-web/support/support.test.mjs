// The donation address appears in four places. If they ever differ, people send money to the wrong
// place, so this test fails the build. Run: node --test tests-web/support/support.test.mjs
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const read = (p) => readFileSync(new URL("../../" + p, import.meta.url), "utf8");
const readme = read("README.md").match(/## Donations[\s\S]*?`([1-9A-HJ-NP-Za-km-z]{32,44})`/)[1];

test("README address is a plausible Solana address", () => assert.match(readme, /^[1-9A-HJ-NP-Za-km-z]{32,44}$/));
test("site page shows the README address", () => {
  const html = read("site/index.html");
  assert.ok(html.includes(`<code data-support-address>${readme}</code>`));
  for (const m of html.matchAll(/solana:([1-9A-HJ-NP-Za-km-z]+)\?amount=/g)) assert.equal(m[1], readme);
});
test("support.js uses the README address", () => {
  assert.equal(read("site/support.js").match(/var ADDRESS = "([^"]+)"/)[1], readme);
});
