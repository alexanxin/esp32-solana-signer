// Fortress vault on devnet: try every rule once.
//
//   npm install
//   PROGRAM_ID=<deployed id> npm run demo
//
// Uses your Solana CLI wallet (~/.config/solana/id.json) as the owner and fee payer.
// Makes a fresh "paper wallet" (rescue key) and a canary key, saved next to this file so you
// can look at them. Costs about 1 devnet SOL, and the rescue step at the end gets it back
// into the paper wallet.
import {
  Connection, Keypair, LAMPORTS_PER_SOL, PublicKey, SystemProgram, Transaction,
  TransactionInstruction, sendAndConfirmTransaction, type Signer,
} from "@solana/web3.js";
import { readFileSync, writeFileSync } from "node:fs";
import { homedir } from "node:os";

const RPC = process.env.RPC ?? "https://api.devnet.solana.com";
const programId = new PublicKey(process.env.PROGRAM_ID ?? "");
const walletPath = process.env.WALLET ?? `${homedir()}/.config/solana/id.json`;
const owner = Keypair.fromSecretKey(Uint8Array.from(JSON.parse(readFileSync(walletPath, "utf8"))));
const conn = new Connection(RPC, "confirmed");

const VAULT_SIZE = 236; // src/vault.rs SIZE
// Pyth's SOL/USD price account (the sponsored feed, same address on devnet and mainnet).
const PYTH_SOL_USD = new PublicKey(process.env.PYTH ?? "7UVimffxr9ow1uXYxsr4LHAcV58mLzhmwaeKvJ1pjLiE");
const RULES = ["Frozen", "NotOwner", "NotRescue", "NotCanary", "TooEarly", "TooManyCanaries",
  "BadLayout", "NothingPending", "AlreadyPending"];
const PRICE = ["NotAPriceAccount", "NotFullyVerified", "WrongFeed", "Stale", "BadPrice"];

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
async function send(label: string, i: TransactionInstruction, signers: Signer[] = []) {
  try {
    await sendAndConfirmTransaction(conn, new Transaction().add(i), [owner, ...signers]);
    console.log(`ok      ${label}`);
  } catch (e: any) {
    const m = /custom program error: 0x([0-9a-f]+)/.exec(String(e?.message ?? e));
    const n = m ? parseInt(m[1], 16) : -1;
    const why = n >= 200 ? `price: ${PRICE[n - 200]}` : n >= 100 ? `rule: ${RULES[n - 100]}` : String(e?.message ?? e).split("\n")[0];
    console.log(`refused ${label}  (${why})`);
  }
}

async function main() {
  const vault = Keypair.generate();
  const paper = Keypair.generate();
  const canary = Keypair.generate();
  const shop = Keypair.generate().publicKey;
  writeFileSync(new URL("./paper-wallet.json", import.meta.url), JSON.stringify([...paper.secretKey]));
  writeFileSync(new URL("./canary.json", import.meta.url), JSON.stringify([...canary.secretKey]));
  console.log("vault  ", vault.publicKey.toBase58());
  console.log("paper  ", paper.publicKey.toBase58(), "(rescue)");

  // 1. Create the vault account (owned by the program) and set it up, in one transaction,
  //    so nobody can sneak in between and claim it.
  const rent = await conn.getMinimumBalanceForRentExemption(VAULT_SIZE);
  await sendAndConfirmTransaction(conn, new Transaction().add(
    SystemProgram.createAccount({ fromPubkey: owner.publicKey, newAccountPubkey: vault.publicKey,
      lamports: rent, space: VAULT_SIZE, programId }),
    ix(2, [[vault.publicKey, false, true], [owner.publicKey, true, false]],
      Buffer.concat([paper.publicKey.toBuffer(), u64(500_000_000n)])), // $500 a day
  ), [owner, vault]);
  console.log("ok      create vault, $500/day, rescue = paper wallet");

  // 2. Deposit: a plain SOL transfer.
  await sendAndConfirmTransaction(conn, new Transaction().add(SystemProgram.transfer({
    fromPubkey: owner.publicKey, toPubkey: vault.publicKey, lamports: sol(1) })), [owner]);
  console.log("ok      deposit 1 SOL");

  const spend = (lamports: bigint) => ix(3, [[vault.publicKey, false, true], [owner.publicKey, true, false],
    [shop, false, true], [PYTH_SOL_USD, false, false]], u64(lamports));
  const v = vault.publicKey;

  await send("spend 0.01 SOL (under $500: goes now)", spend(sol(0.01)));
  await send("spend 50 SOL (over $500: waits 7 days)", spend(sol(50)));
  await send("run the waiting one now", ix(4, [[v, false, true], [owner.publicKey, true, false], [shop, false, true]]));
  await send("cancel it (paper wallet)", ix(5, [[v, false, true], [paper.publicKey, true, false]]), [paper]);
  await send("add a canary", ix(7, [[v, false, true], [owner.publicKey, true, false]], canary.publicKey.toBuffer()));
  await send("canary signs: freeze", ix(8, [[v, false, true], [canary.publicKey, true, false]]), [canary]);
  await send("spend 0.01 SOL while frozen", spend(sol(0.01)));
  await send("rescue everything to the paper wallet",
    ix(6, [[v, false, true], [paper.publicKey, true, true]]), [paper]);

  console.log("paper wallet now holds", (await conn.getBalance(paper.publicKey)) / LAMPORTS_PER_SOL, "SOL");
}

main().catch((e) => { console.error(e); process.exit(1); });
