// Fortress vault on devnet: try every rule once.
//
//   npm install
//   PROGRAM_ID=<deployed id> npm run demo
//
// Uses your Solana CLI wallet (~/.config/solana/id.json) as the owner and fee payer.
// Makes a fresh "paper wallet" (the rescue ADDRESS, a normal Solana wallet you can import into
// Phantom) and a canary secret, saved next to this file so you can look at them. The rescue KEY is
// separate: a quantum-safe one-time Winternitz key (client/rescue.seed) that can only say
// "move everything to the paper wallet". Costs about 1 devnet SOL; the rescue at the end sends
// it to the paper wallet. The rescue delay is 10 seconds here (7 days in real use).
//
// Every spend also needs the owner's Falcon-512 signature (quantum-safe). Sigly will make
// those on the device; here `cargo run --example falcon_tool` stands in for it, with a key
// in client/falcon.sk. The signature is too big for a transaction next to everything else,
// so it is uploaded into a buffer account first, then the spend reads it from there.
import {
  ComputeBudgetProgram, Connection, Keypair, LAMPORTS_PER_SOL, PublicKey, SystemProgram, Transaction,
  TransactionInstruction, sendAndConfirmTransaction, type Signer,
} from "@solana/web3.js";
import { execFileSync } from "node:child_process";
import { createServer } from "node:http";
import { createHash, randomBytes } from "node:crypto";
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { homedir } from "node:os";

const RPC = process.env.RPC ?? "https://api.devnet.solana.com";
const programId = new PublicKey(process.env.PROGRAM_ID ?? "");
const walletPath = process.env.WALLET ?? `${homedir()}/.config/solana/id.json`;
const owner = Keypair.fromSecretKey(Uint8Array.from(JSON.parse(readFileSync(walletPath, "utf8"))));
const conn = new Connection(RPC, "confirmed");

const VAULT_SIZE = 1320;  // src/vault.rs SIZE
const BUFFER_SIZE = 1725; // src/buffer.rs SIZE
const HERE = fileURLToPath(new URL(".", import.meta.url));

// Falcon, via the Rust helper (the stand-in for Sigly).
function falcon(...args: string[]) {
  return execFileSync("cargo", ["run", "-q", "--release", "--example", "falcon_tool", "--", ...args],
    { cwd: `${HERE}..`, encoding: "utf8" }).trim();
}
// SIGNER=sigly: the Falcon key and signatures come from Sigly over Bluetooth instead. The demo
// serves a small page (sigly.html) at http://127.0.0.1:8787; open it in Chrome, press Connect,
// and approve each request on Sigly (unlocked, Signer mode). The page speaks the same Ledger
// Bluetooth protocol as Phantom, plus Sigly's two Falcon commands:
//   E0 40  -> the Falcon public key        E0 41 + 94-byte request -> the Falcon signature
const SIGLY = process.env.SIGNER === "sigly";
function startBridge() {
  const page = readFileSync(`${HERE}sigly.html`);
  const queue: { id: number; what: string; apdu: string }[] = [];
  const waiting = new Map<number, (out: string) => void>();
  createServer((req, res) => {
    if (req.url === "/") { res.writeHead(200, { "content-type": "text/html" }); res.end(page); return; }
    if (req.url === "/next") {
      const job = queue.shift();
      if (!job) { res.writeHead(204); res.end(); return; }
      res.writeHead(200, { "content-type": "application/json" }); res.end(JSON.stringify(job)); return;
    }
    if (req.url === "/done" && req.method === "POST") {
      let body = "";
      req.on("data", (c) => (body += c));
      req.on("end", () => { const { id, out } = JSON.parse(body); waiting.get(id)?.(out); waiting.delete(id); res.end(); });
      return;
    }
    res.writeHead(404); res.end();
  }).listen(8787, "127.0.0.1");
  console.log("sigly   open http://127.0.0.1:8787 in Chrome and press Connect");
  let next = 1;
  return (what: string, apdu: Buffer) => new Promise<Buffer>((resolve, reject) => {
    const id = next++;
    queue.push({ id, what, apdu: apdu.toString("hex") });
    waiting.set(id, (out) => {
      const b = Buffer.from(out, "hex");
      const sw = b.subarray(-2).toString("hex");
      if (sw === "9000") resolve(b.subarray(0, -2));
      else reject(new Error(`Sigly answered ${sw}${sw === "6985" ? " (refused or locked)" : ""}`));
    });
  });
}
const sigly = SIGLY ? startBridge() : null;
const siglyApdu = (ins: number, data: Buffer) => Buffer.concat([Buffer.from([0xe0, ins, 0, 0, data.length]), data]);

// Pyth's SOL/USD price account (the sponsored feed, same address on devnet and mainnet).
const PYTH_SOL_USD = new PublicKey(process.env.PYTH ?? "7UVimffxr9ow1uXYxsr4LHAcV58mLzhmwaeKvJ1pjLiE");
const RULES = ["Frozen", "NotOwner", "NotRescue", "NotCanary", "TooEarly", "TooManyCanaries",
  "BadLayout", "NothingPending", "AlreadyPending", "RescueKeyUsed", "NoRescue", "BadDelay", "NotEmpty"];
const PRICE = ["NotAPriceAccount", "NotFullyVerified", "WrongFeed", "Stale", "BadPrice"];

// Write bytes into the buffer at `offset` (counted from byte 32, after the uploader).
const writeBuf = (buf: PublicKey, offset: number, bytes: Buffer) => new TransactionInstruction({
  programId,
  keys: [{ pubkey: buf, isSigner: false, isWritable: true }, { pubkey: owner.publicKey, isSigner: true, isWritable: false }],
  data: Buffer.concat([Buffer.from([0, offset & 0xff, offset >> 8]), bytes]),
});

// The free devnet server allows only a few requests a second ("429 Too many requests"), so
// wait a little before each transaction. With your own RPC (RPC=...), set PACE_MS=0.
const PACE_MS = Number(process.env.PACE_MS ?? 1500);
const pace = () => new Promise((r) => setTimeout(r, PACE_MS));
const sendTx = async (tx: Transaction, signers: Signer[]) => { await pace(); return sendAndConfirmTransaction(conn, tx, signers); };

const u64 = (n: bigint) => { const b = Buffer.alloc(8); b.writeBigUInt64LE(n); return b; };
const sol = (n: number) => BigInt(Math.round(n * LAMPORTS_PER_SOL));

function ix(op: number, keys: [PublicKey, boolean, boolean][], args: Buffer = Buffer.alloc(0)) {
  return new TransactionInstruction({
    programId,
    keys: keys.map(([pubkey, isSigner, isWritable]) => ({ pubkey, isSigner, isWritable })),
    data: Buffer.concat([Buffer.from([op]), args]),
  });
}

// Send, and turn the program's error number back into the rule's name.
async function send(label: string, i: TransactionInstruction, signers: Signer[] = [], units = 200_000) {
  try {
    const tx = new Transaction().add(ComputeBudgetProgram.setComputeUnitLimit({ units })).add(i);
    const sig = await sendTx(tx, [owner, ...signers]);
    // How much compute this step used (the budget is 1.4 million per transaction).
    const got = await conn.getTransaction(sig, { commitment: "confirmed", maxSupportedTransactionVersion: 0 });
    const cu = got?.meta?.computeUnitsConsumed;
    console.log(`ok      ${label}${cu ? `  [${cu.toLocaleString()} CU]` : ""}`);
  } catch (e: any) {
    const m = /custom program error: 0x([0-9a-f]+)/.exec(String(e?.message ?? e));
    const n = m ? parseInt(m[1], 16) : -1;
    const why = n === 300 ? "falcon: wrong signature" : n === 301 ? "winternitz: wrong signature" : n >= 200 ? `price: ${PRICE[n - 200]}` : n >= 100 ? `rule: ${RULES[n - 100]}` : String(e?.message ?? e).split("\n")[0];
    console.log(`refused ${label}  (${why})`);
  }
}

async function main() {
  const vault = Keypair.generate();
  const paper = Keypair.generate();
  const canary = randomBytes(32); // a tripwire secret: revealing it freezes the vault
  const shop = Keypair.generate().publicKey;
  writeFileSync(new URL("./paper-wallet.json", import.meta.url), JSON.stringify([...paper.secretKey]));
  writeFileSync(new URL("./canary.txt", import.meta.url), canary.toString("hex"));
  console.log("vault  ", vault.publicKey.toBase58());
  console.log("paper  ", paper.publicKey.toBase58(), "(rescue)");

  // 0. Your Falcon key (made once), and a buffer account that carries it and the signatures.
  let falconPk: Buffer;
  if (sigly) {
    falconPk = await sigly("the Falcon public key (no approval needed)", siglyApdu(0x40, Buffer.alloc(0)));
  } else {
    if (!existsSync(`${HERE}falcon.sk`)) falcon("keygen", HERE);
    falconPk = readFileSync(`${HERE}falcon.pk`);
  }
  const buf = Keypair.generate();
  await sendTx(new Transaction().add(SystemProgram.createAccount({
    fromPubkey: owner.publicKey, newAccountPubkey: buf.publicKey,
    lamports: await conn.getMinimumBalanceForRentExemption(BUFFER_SIZE), space: BUFFER_SIZE, programId,
  })), [owner, buf]);
  await sendTx(new Transaction().add(writeBuf(buf.publicKey, 2, falconPk)), [owner]);
  console.log("ok      falcon key uploaded");

  // The paper rescue key: only its hash goes on-chain.
  const DELAY = 10;
  const rescueKey = Buffer.from(falcon("wots-keygen", HERE), "hex");

  // 1. Create the vault account (owned by the program) and set it up, in one transaction,
  //    so nobody can sneak in between and claim it.
  const rent = await conn.getMinimumBalanceForRentExemption(VAULT_SIZE);
  await sendTx(new Transaction().add(
    SystemProgram.createAccount({ fromPubkey: owner.publicKey, newAccountPubkey: vault.publicKey,
      lamports: rent, space: VAULT_SIZE, programId }),
    ix(2, [[vault.publicKey, false, true], [owner.publicKey, true, false], [buf.publicKey, false, false]],
      Buffer.concat([paper.publicKey.toBuffer(), rescueKey, u64(500_000_000n), u64(BigInt(DELAY))])), // $500 a day
  ), [owner, vault]);
  console.log(`ok      create vault, $500/day, rescue to paper wallet after ${DELAY} s`);

  // 1b. A vault you no longer need: once empty, closing it gives the rent deposit back.
  const spare = Keypair.generate();
  await sendTx(new Transaction().add(
    SystemProgram.createAccount({ fromPubkey: owner.publicKey, newAccountPubkey: spare.publicKey,
      lamports: rent, space: VAULT_SIZE, programId }),
    ix(2, [[spare.publicKey, false, true], [owner.publicKey, true, false], [buf.publicKey, false, false]],
      Buffer.concat([paper.publicKey.toBuffer(), rescueKey, u64(500_000_000n), u64(BigInt(DELAY))])),
  ), [owner, spare]);
  await falconUpload(Buffer.concat([Buffer.from("fortress-close"), spare.publicKey.toBuffer(),
    owner.publicKey.toBuffer(), u64(0n), u64(0n)]));
  await send(`close an empty spare vault (${rent / LAMPORTS_PER_SOL} SOL rent back)`, ix(11, [[spare.publicKey, false, true],
    [owner.publicKey, true, true], [owner.publicKey, false, true], [buf.publicKey, false, false]]), [], 400_000);

  // 2. Deposit: a plain SOL transfer.
  await sendTx(new Transaction().add(SystemProgram.transfer({
    fromPubkey: owner.publicKey, toPubkey: vault.publicKey, lamports: sol(1) })), [owner]);
  console.log("ok      deposit 1 SOL");
  await send("close the vault while it holds SOL", ix(11, [[vault.publicKey, false, true],
    [owner.publicKey, true, true], [owner.publicKey, false, true], [buf.publicKey, false, false]]));

  // A spend: sign (vault, to, lamports, counter) with Falcon, upload it, then spend.
  const message = (to: PublicKey, lamports: bigint, count: bigint) => Buffer.concat([
    Buffer.from("fortress-spend"), vault.publicKey.toBuffer(), to.toBuffer(), u64(lamports), u64(count)]);
  const count = async () => (await conn.getAccountInfo(vault.publicKey))!.data.readBigUInt64LE(236);
  const spendIx = (lamports: bigint) => ix(3, [[vault.publicKey, false, true], [owner.publicKey, true, false],
    [shop, false, true], [PYTH_SOL_USD, false, false], [buf.publicKey, false, false]], u64(lamports));
  // Falcon-sign `msg` (Sigly's job) and put signature + message in the buffer.
  async function falconUpload(msg: Buffer) {
    const sig = sigly
      ? await sigly(`a Falcon signature for "${msg.subarray(0, 14)}"`, siglyApdu(0x41, msg))
      : Buffer.from(falcon("sign", HERE, msg.toString("hex")), "hex");
    const len = Buffer.alloc(2); len.writeUInt16LE(msg.length);
    await sendTx(new Transaction()
      .add(writeBuf(buf.publicKey, 0, len))
      .add(writeBuf(buf.publicKey, 2 + 897, Buffer.concat([sig, msg]))), [owner]);
  }
  async function spend(label: string, lamports: bigint, signedLamports = lamports) {
    try {
      await falconUpload(message(shop, signedLamports, await count()));
    } catch (e: any) {
      console.log(`refused ${label}  (${e.message})`);  // e.g. rejected on Sigly
      return;
    }
    await send(label, spendIx(lamports), [], 400_000);
  }
  // Owner actions on the rescue, Falcon-signed like a spend: 9 stop, 10 new rescue key.
  const tagged = async (tag: string, target: Buffer) => Buffer.concat([
    Buffer.from(tag), vault.publicKey.toBuffer(), target, u64(0n), u64(await count())]);
  // Rescue: sign "everything to the paper wallet" with the paper key, upload it (1,088 bytes,
  // two transactions), then anyone can send it. Same instruction later finishes a slow rescue.
  async function uploadRescueSig() {
    const sig = Buffer.from(falcon("wots-sign", HERE, vault.publicKey.toBuffer().toString("hex"),
      paper.publicKey.toBuffer().toString("hex")), "hex");
    await sendTx(new Transaction().add(writeBuf(buf.publicKey, 2, sig.subarray(0, 544))), [owner]);
    await sendTx(new Transaction().add(writeBuf(buf.publicKey, 2 + 544, sig.subarray(544))), [owner]);
  }
  const rescueIx = () => ix(6, [[vault.publicKey, false, true], [owner.publicKey, true, false],
    [paper.publicKey, false, true], [buf.publicKey, false, false]]);
  const v = vault.publicKey;

  await spend("spend 0.01 SOL with Falcon (under $500: goes now)", sol(0.01));
  await spend("spend 0.02 SOL, but Falcon signed 0.01", sol(0.02), sol(0.01));
  await spend("spend 50 SOL (over $500: waits 7 days)", sol(50));
  await send("run the waiting one now", ix(4, [[v, false, true], [owner.publicKey, true, false], [shop, false, true]]));
  await send("cancel it (owner)", ix(5, [[v, false, true], [owner.publicKey, true, false]]));

  // Slow rescue: someone found the paper key? The owner has DELAY seconds to stop it.
  await uploadRescueSig();
  await send("rescue with the paper key (starts the clock)", rescueIx(), [], 1_400_000);
  await send("finish the rescue right away", rescueIx());
  await falconUpload(await tagged("fortress-cnclr", v.toBuffer()));
  await send("owner stops the rescue (Falcon)", ix(9, [[v, false, true], [owner.publicKey, true, false], [buf.publicKey, false, false]]), [], 400_000);
  await uploadRescueSig();
  await send("rescue again with the same paper key", rescueIx(), [], 1_400_000);
  // That key is spent (one-time), so the owner prints a new paper key.
  const newKey = Buffer.from(falcon("wots-keygen", HERE), "hex");
  await falconUpload(await tagged("fortress-rskey", newKey));
  await send("owner sets a new paper key (Falcon)", ix(10, [[v, false, true], [owner.publicKey, true, false], [buf.publicKey, false, false]], newKey), [], 400_000);

  // The vault only learns the canary's hash. Revealing the secret (anyone can) freezes it.
  const canaryHash = createHash("sha256").update("fortress-canary").update(canary).digest();
  await send("add a canary (its hash)", ix(7, [[v, false, true], [owner.publicKey, true, false]], canaryHash));
  await send("reveal a wrong secret", ix(8, [[v, false, true], [owner.publicKey, true, false]], randomBytes(32)));
  await send("reveal the canary secret: freeze", ix(8, [[v, false, true], [owner.publicKey, true, false]], canary));
  // FREEZE_WAIT=300: stay frozen for that many seconds before the rescue closes the vault, so
  // a Sigly Dashboard watching this vault (setup page > Your Fortress vault) has time to see it.
  const freezeWait = Number(process.env.FREEZE_WAIT ?? 0);
  if (freezeWait > 0) {
    console.log(`wait    ${freezeWait} s frozen (vault ${vault.publicKey.toBase58()})`);
    await new Promise((r) => setTimeout(r, freezeWait * 1000));
  }
  await spend("spend 0.01 SOL while frozen", sol(0.01));
  await uploadRescueSig();
  await send("rescue with the new paper key (frozen: pays everything, closes the vault)", rescueIx(), [], 1_400_000);
  await send("close the signature buffer (rent back)", ix(12, [[buf.publicKey, false, true],
    [owner.publicKey, true, true], [owner.publicKey, false, true]]));

  const rescued = await conn.getBalance(paper.publicKey);
  console.log("paper wallet now holds", rescued / LAMPORTS_PER_SOL, "SOL");

  // After a rescue the money is a normal wallet's: its own key moves it. Here, back to you
  // (the paper wallet pays the 5,000-lamport fee), so test runs don't pile up.
  await sendTx(new Transaction().add(SystemProgram.transfer({
    fromPubkey: paper.publicKey, toPubkey: owner.publicKey, lamports: rescued - 5000 })), [paper]);
  console.log("ok      swept", (rescued - 5000) / LAMPORTS_PER_SOL, "SOL back to your wallet");
}

main().then(() => process.exit(0)).catch((e) => { console.error(e); process.exit(1); });
