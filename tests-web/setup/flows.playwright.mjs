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
   if(line==="STATUS") say("LOCK> state="+({locked:"locked",unlocked:"unlocked",nowallet:"no-wallet"})[st]+" tries_left="+tries);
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
await br.close();
