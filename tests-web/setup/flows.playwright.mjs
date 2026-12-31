// Browser flow check for the Mini setup page, with a fake USB port (no board needed).
// Not part of CI (CI has no browser); run by hand:  node tests-web/setup/flows.playwright.mjs
// Needs Playwright and a static server on :8766 serving ./site  (cd site && python3 -m http.server 8766)
import { createRequire } from "node:module";
const { chromium } = createRequire(import.meta.url)("playwright");
import assert from "node:assert/strict";

const URL = "http://localhost:8766/mini/setup/";
// state: "locked" | "unlocked" | "nowallet"; password is "right passphrase"
const fake = (state) => `(() => { let st=${JSON.stringify(state)}, tries=5; window.__sent=[];
 Object.defineProperty(navigator,"serial",{configurable:true,value:{addEventListener(){},requestPort:async()=>{
  let ctl; const enc=new TextEncoder(); const readable=new ReadableStream({start(c){ctl=c}}); const say=t=>ctl.enqueue(enc.encode(t+"\\n"));
  const writable=new WritableStream({write(ch){for(const line of new TextDecoder().decode(ch).split("\\n").filter(Boolean)){
   window.__sent.push(line.startsWith("UNLOCK")?"UNLOCK ***":line);
   if(line==="STATUS") say("LOCK> state="+({locked:"locked",unlocked:"unlocked",nowallet:"no-wallet",open:"open-wallet-no-passphrase"})[st]+" tries_left="+tries);
   else if(line.startsWith("SETUP ")){say("SETUP> OK press BOOT");setTimeout(()=>{for(let i=1;i<=24;i++)say("SETUP> "+i+" word"+i);say("SETUP> END write them down");say("SETUP> CHECK 3 9 20 : send CHECK <word> <word> <word>")},100)}
   else if(line.startsWith("CHECK ")){st="unlocked";if(window.__addr)say("SETUP> ADDR "+window.__addr);say("SETUP> DONE saved");window.__relock=()=>{st="locked"}}
   else if(line.startsWith("UNLOCK ")) setTimeout(()=>{ if(line.slice(7)==="right passphrase"){st="unlocked";say("LOCK> unlocked")} else {tries--; say(tries<=0?"LOCK> wrong too many times: the board is erased. Restore with your 24 words":"LOCK> wrong passphrase, "+tries+" tries left")}},30);
  }}});
  return {open:async()=>{},close:async()=>{},readable,writable};}}}); })();`;

const br = await chromium.launch();
async function page(state, { blockStorage = false, seen = false } = {}) {
  const ctx = await br.newContext({ viewport: { width: 400, height: 800 } });
  const p = await ctx.newPage();
  p.errs = []; p.on("pageerror", (e) => p.errs.push(String(e)));
  await p.addInitScript(fake(state));
  if (blockStorage) await p.addInitScript(`Object.defineProperty(window,"localStorage",{get(){throw new DOMException("blocked","SecurityError")}});`);
  await p.goto(URL); await p.waitForTimeout(200);
  if (seen) { await p.evaluate(() => localStorage.setItem("sigly-mini-seen", "1")); await p.reload(); await p.waitForTimeout(200); }
  return p;
}
const vis = (p, id) => p.locator("#" + id).isVisible();
const unlockWith = async (p, pass) => { await p.click("#ch-unlock"); await p.fill("#pass-later", pass); await p.click("#btn-later-go"); await p.waitForTimeout(500); };
let n = 0; const ok = (m) => console.log("ok", ++n, m);

{ // order: new visitor sees Set up first; returning sees Unlock first
  const p = await page("locked");
  assert.equal(await p.locator("#choices button").first().getAttribute("id"), "ch-setup"); ok("new visitor: Set up first");
  const q = await page("locked", { seen: true });
  assert.equal(await q.locator("#choices button").first().getAttribute("id"), "ch-unlock"); ok("returning visitor: Unlock first");
}
{ // locked + right passphrase
  const p = await page("locked", { seen: true }); await unlockWith(p, "right passphrase");
  assert(await vis(p, "s-unlocked")); assert.deepEqual(await p.evaluate(() => window.__sent), ["STATUS", "UNLOCK ***"]); assert.deepEqual(p.errs, []); ok("locked + right passphrase -> Unlocked");
}
{ // wrong passphrase, then a message with tries left and the page stays usable
  const p = await page("locked"); await unlockWith(p, "wrong passphrase!");
  assert(await vis(p, "s-later")); assert.match(await p.textContent("#later-msg"), /4 tries left/); assert.equal(await p.textContent("#btn-later-go"), "Try again");
  await p.fill("#pass-later", "right passphrase"); await p.click("#btn-later-go"); await p.waitForTimeout(500);
  assert(await vis(p, "s-unlocked")); ok("wrong passphrase -> message, then right one works");
}
{ // already unlocked: no UNLOCK sent
  const p = await page("unlocked"); await unlockWith(p, "right passphrase");
  assert(await vis(p, "s-unlocked")); assert.deepEqual(await p.evaluate(() => window.__sent), ["STATUS"]); ok("already unlocked -> Unlocked, passphrase never sent");
}
{ // no wallet yet
  const p = await page("nowallet"); await unlockWith(p, "right passphrase");
  assert(await vis(p, "s-later")); assert.match(await p.textContent("#later-msg"), /no wallet yet/); assert.deepEqual(await p.evaluate(() => window.__sent), ["STATUS"]); ok("no wallet -> told to set up, passphrase never sent");
}
{ // storage blocked: page still works
  const p = await page("locked", { blockStorage: true });
  assert(await vis(p, "s-home")); await unlockWith(p, "right passphrase");
  assert(await vis(p, "s-unlocked")); assert.deepEqual(p.errs, []); ok("storage blocked -> still works, no errors");
}
{ // erased after the last wrong try
  const p = await page("locked");
  await p.click("#ch-unlock");
  for (let i = 0; i < 8 && !(await vis(p, "s-wipe")); i++) { await p.fill("#pass-later", "wrong passphrase!"); await p.click("#btn-later-go"); await p.waitForTimeout(500); }
  assert(await vis(p, "s-wipe")); ok("five wrong -> erased screen");
}
{ // erased screen title is neutral after an unlock attempt
  const p = await page("locked");
  await p.click("#ch-unlock");
  for (let i = 0; i < 8 && !(await vis(p, "s-wipe")); i++) { await p.fill("#pass-later", "wrong passphrase!"); await p.click("#btn-later-go"); await p.waitForTimeout(500); }
  assert.equal(await p.textContent("#title"), "Sigly Mini"); ok("erased screen title is neutral (unlock mode)");
}
{ // Unlock first, then setup, then "It did not work" after the board relocked: wording must be the pairing wording
  const p = await page("locked");
  await unlockWith(p, "right passphrase"); assert(await vis(p, "s-unlocked"));
  await p.click("#btn-unlocked-home"); await p.click("#ch-setup");
  await p.fill("#pass1", "right passphrase"); await p.fill("#pass2", "right passphrase"); await p.click("#btn-connect"); await p.waitForTimeout(600);
  await p.click("#btn-written"); await p.waitForTimeout(200);
  await p.fill("#a0", "word3"); await p.fill("#a1", "word9"); await p.fill("#a2", "word20"); await p.click("#btn-check"); await p.waitForTimeout(500);
  assert(await vis(p, "s-pair1")); await p.click("#btn-pair1"); await p.evaluate(() => window.__relock());
  await p.click("#btn-pair-retry"); await p.waitForTimeout(800);
  assert(await vis(p, "s-later")); assert.match(await p.textContent("#later-msg"), /locked itself again/);
  assert.equal(await p.textContent("#later-h"), "Type your passphrase"); assert.equal(await p.textContent("#btn-later-go"), "Continue");
  assert.equal(await p.textContent("#title"), "Connect a phone"); assert(await p.locator("#pn0").isVisible()); ok("relock path uses pairing wording after an earlier Unlock");
}
{ // a Mini with no passphrase never locks: no "locks after 5 minutes" lines
  const p = await page("open"); await unlockWith(p, "right passphrase");
  assert(await vis(p, "s-unlocked")); assert.equal(await p.locator("#unl-notes").isVisible(), false);
  assert.match(await p.textContent("#unl-h"), /no passphrase/); assert.deepEqual(await p.evaluate(() => window.__sent), ["STATUS"]); ok("open wallet -> no lock claims, passphrase never sent");
}
{ // the new wallet's address (newer firmware) shows with a copy button; old firmware shows no box
  const A = "3Cy3YNTFywCmxoxt8n7UH6hg6dLo5uACowX3CFceaSnx";
  for (const addr of [A, null]) {
    const p = await page("nowallet");
    if (addr) await p.evaluate((a) => { window.__addr = a; }, addr);
    await p.click("#ch-setup");
    await p.fill("#pass1", "right passphrase"); await p.fill("#pass2", "right passphrase"); await p.click("#btn-connect"); await p.waitForTimeout(600);
    await p.click("#btn-written"); await p.waitForTimeout(200);
    await p.fill("#a0", "word3"); await p.fill("#a1", "word9"); await p.fill("#a2", "word20"); await p.click("#btn-check"); await p.waitForTimeout(500);
    await p.click("#btn-pair1"); await p.waitForTimeout(300); await p.click("#btn-pair2"); await p.waitForTimeout(300);
    assert(await vis(p, "s-done"));
    assert.equal(await vis(p, "addr-box"), !!addr);
    if (addr) {
      assert.equal(await p.textContent("#addr-text"), A);
      await p.context().grantPermissions(["clipboard-read", "clipboard-write"]);
      await p.click("#btn-copy"); await p.waitForTimeout(200);
      assert.equal(await p.evaluate(() => navigator.clipboard.readText()), A);
      assert.match(await p.textContent("#addr-hint"), /Copied/);
    }
    assert.deepEqual(p.errs, []);
    ok(addr ? "done screen shows the address and copies it" : "old firmware: no address box");
  }
}
await br.close();
