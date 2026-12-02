// Milestone 1 on devnet: upload a Falcon-512 key + signature into a buffer account, ask the
// program to verify it, and print the compute units it used.
//
//   npm install
//   PROGRAM_ID=<deployed id> npm run measure
//
// Uses your Solana CLI wallet (~/.config/solana/id.json) on devnet. Costs ~0.013 SOL rent
// for the 1,725-byte buffer plus a few fees.
import {
  ComputeBudgetProgram, Connection, Keypair, PublicKey, SystemProgram, Transaction,
  TransactionInstruction, sendAndConfirmTransaction,
} from "@solana/web3.js";
import { readFileSync } from "node:fs";
import { homedir } from "node:os";

const RPC = process.env.RPC ?? "https://api.devnet.solana.com";
const programId = new PublicKey(process.env.PROGRAM_ID ?? "");
const walletPath = process.env.WALLET ?? `${homedir()}/.config/solana/id.json`;
const payer = Keypair.fromSecretKey(Uint8Array.from(JSON.parse(readFileSync(walletPath, "utf8"))));
const conn = new Connection(RPC, "confirmed");

const BUFFER_SIZE = 1725;       // src/buffer.rs SIZE
const body = readFileSync(new URL("./fixture.bin", import.meta.url)); // from make_fixture
const PIECE = 900;              // fits one transaction with room for the signature + keys

async function main() {
  // 1. The buffer account, owned by the program.
  const buffer = Keypair.generate();
  const rent = await conn.getMinimumBalanceForRentExemption(BUFFER_SIZE);
  await sendAndConfirmTransaction(conn, new Transaction().add(SystemProgram.createAccount({
    fromPubkey: payer.publicKey, newAccountPubkey: buffer.publicKey,
    lamports: rent, space: BUFFER_SIZE, programId,
  })), [payer, buffer]);
  console.log(`buffer ${buffer.publicKey.toBase58()} (rent ${rent / 1e9} SOL)`);

  // 2. Upload in pieces: [0, offset u16 LE, bytes...]
  let uploads = 0;
  for (let off = 0; off < body.length; off += PIECE) {
    const piece = body.subarray(off, off + PIECE);
    const data = Buffer.alloc(3 + piece.length);
    data[0] = 0;
    data.writeUInt16LE(off, 1);
    piece.copy(data, 3);
    await sendAndConfirmTransaction(conn, new Transaction().add(new TransactionInstruction({
      programId, data,
      keys: [
        { pubkey: buffer.publicKey, isSigner: false, isWritable: true },
        { pubkey: payer.publicKey, isSigner: true, isWritable: false },
      ],
    })), [payer]);
    uploads++;
  }
  console.log(`uploaded ${body.length} bytes in ${uploads} transactions`);

  // 3. Verify, with the maximum compute budget so we see the real cost even if it's high.
  const sig = await sendAndConfirmTransaction(conn, new Transaction()
    .add(ComputeBudgetProgram.setComputeUnitLimit({ units: 1_400_000 }))
    .add(new TransactionInstruction({
      programId, data: Buffer.from([1]),
      keys: [{ pubkey: buffer.publicKey, isSigner: false, isWritable: false }],
    })), [payer]);
  const tx = await conn.getTransaction(sig, { commitment: "confirmed", maxSupportedTransactionVersion: 0 });
  for (const line of tx?.meta?.logMessages ?? []) console.log("  " + line);
  console.log(`whole transaction: ${tx?.meta?.computeUnitsConsumed} CU (go if under 400,000)`);
}

main().catch((e) => { console.error(e); process.exit(1); });
