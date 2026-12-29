// Run: node --test tests-web/setup/
// The setup page keeps its code inline (its security policy allows no other scripts), so this
// test cuts the marked "lockparse" block out of the page and runs it.
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import vm from "node:vm";

const here = dirname(fileURLToPath(import.meta.url));
const html = readFileSync(join(here, "..", "..", "site", "mini", "setup", "index.html"), "utf8");
const block = /\/\/ <lockparse>([\s\S]*?)\/\/ <\/lockparse>/.exec(html);
assert.ok(block, "the lockparse block is missing from the setup page");
const ctx = vm.createContext({});
vm.runInContext(block[1] + "\nthis.parseLockLine = parseLockLine;", ctx);
const parse = (l) => ctx.parseLockLine(l);

test("STATUS lines", () => {
  assert.deepEqual({ ...parse("state=locked tries_left=5") }, { kind: "locked", tries: 5 });
  assert.deepEqual({ ...parse("state=locked tries_left=1") }, { kind: "locked", tries: 1 });
  assert.equal(parse("state=unlocked tries_left=5").kind, "unlocked");
  assert.equal(parse("state=open-wallet-no-passphrase tries_left=5").kind, "open");
  assert.equal(parse("state=no-wallet tries_left=5").kind, "nowallet");
  assert.equal(parse("state=something-new").kind, "unknown");
});

test("UNLOCK answers, worded exactly as src/main.cpp says them", () => {
  assert.equal(parse("unlocked").kind, "unlocked-now");
  assert.equal(parse("already unlocked").kind, "unlocked");
  assert.deepEqual({ ...parse("wrong passphrase, 3 tries left") }, { kind: "wrong", tries: 3 });
  assert.equal(parse("wrong too many times: the board is erased. Restore with your 24 words").kind, "erased");
  assert.equal(parse("not enough memory right now, try again").kind, "memory");
  assert.equal(parse("not allowed (8 to 64 letters, digits, spaces, symbols)").kind, "notallowed");
  assert.equal(parse("locked (asked to)").kind, "other");
});

test("the wording the page relies on still exists in the firmware", () => {
  const main = readFileSync(join(here, "..", "..", "src", "main.cpp"), "utf8");
  for (const needle of ['"unlocked"', '"already unlocked"', "wrong passphrase, %d tries left", "wrong too many times", "not enough memory right now", "not allowed (", "LOCK> state=%s tries_left=%d"]) {
    assert.ok(main.includes(needle), "src/main.cpp no longer says: " + needle);
  }
});
