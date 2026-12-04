#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads a Solana transaction message (the bytes the wallet asks us to sign) and pulls out
// what a human needs to see before approving: what kind of transaction, how much, to whom,
// and the network fee.
//
// We understand two kinds, with or without the Compute Budget instructions wallets add for
// priority fees:
//  - a plain SOL transfer (System Program "Transfer"),
//  - a token send (Token Program "TransferChecked"), optionally after creating the
//    recipient's token account,
//  - a Jupiter swap between two well-known tokens (see "Reading a Jupiter swap" in
//    tx_decode.cpp for how we prove which tokens).
// Everything else is "unknown": we still list which programs it talks to, and the screen
// warns the human.

constexpr size_t kMaxListedPrograms = 4;

// The longest note (SPL Memo) we show; a longer one is cut and ends in "...".
constexpr size_t kMaxMemoText = 40;

// A priority fee above this is almost always a trick (or a mistake): 0.01 SOL.
constexpr uint64_t kHighFeeLamports = 10000000;

// Red flags: instructions that can hand your funds to someone else without a plain
// "send X SOL to Y". We spot them when the transaction calls the program directly.
// A program can still do these things inside itself (a "CPI"), which we can't see:
// that's why unknown transactions stay blocked unless you turn them on in Settings.
enum TxRisk : uint8_t {
  kRiskApprove = 1 << 0,    // Token Approve: someone else may spend your tokens later
  kRiskAuthority = 1 << 1,  // Token SetAuthority / nonce authority: hands over control
  kRiskAssign = 1 << 2,     // System Assign: gives your account to another program
  kRiskNonce = 1 << 3,      // durable nonce: the signature never expires
  kRiskHighFee = 1 << 4,    // fee above kHighFeeLamports
};

struct TxSummary {
  enum Kind { kUnknown, kSolTransfer, kTokenTransfer, kSwap };

  bool valid;            // false = the bytes don't look like a Solana message at all
  Kind kind;
  bool versioned;        // "v0" message (may use address lookup tables)

  // kSolTransfer only:
  uint64_t lamports;     // 1 SOL = 1,000,000,000 lamports

  // Both kinds: who sends (the signer) and who receives.
  uint8_t from[32];
  uint8_t to[32];        // a token send: the recipient's wallet when we can prove it, else
                         // their token account (see toIsTokenAccount)

  // kTokenTransfer only:
  uint64_t tokenAmount;  // in the token's smallest unit: 1 USDC = 1,000,000 (6 decimals)
  uint8_t decimals;
  uint8_t mint[32];      // which token
  bool toIsTokenAccount; // true = `to` is a token account; its owner isn't in the transaction

  uint64_t feeLamports;  // base fee (5000 per signature) + priority fee
  uint8_t risks;         // TxRisk bits, 0 = none spotted

  // A swap through a well-known swap engine ("Jupiter", "DFlow"), or nullptr. Set for every
  // swap we spot, also the ones we can't read (then kind stays kUnknown: DFlow publishes no
  // layout, and a Jupiter swap with a token we don't know is unknown too).
  const char* swapEngine;

  // kSwap only. `from` is your wallet (the one whose tokens are swapped).
  bool exactOut;               // you named what you get ("exact out"); else what you give
  uint64_t swapInAmount;       // you give exactly this, or (exact out) at most this
  uint64_t swapInQuoted;       // what the route expects to take (= swapInAmount when exact in)
  uint8_t swapInDecimals;
  const char* swapInSymbol;    // "JUP": from our known-token list, never from the transaction
  const char* swapInMint;      // its mint address (text), for the "≈ $" line
  uint64_t swapOutQuoted;      // what the route expects to give you (exact out: the amount)
  uint64_t swapOutMin;         // the least you can get, else the swap fails on-chain
  uint8_t swapOutDecimals;
  const char* swapOutSymbol;   // "SOL" when the wrapped SOL comes back to your wallet as SOL
  const char* swapOutMint;
  uint16_t slippageBps;        // 100 bps = 1%
  uint16_t platformFeeBps;     // the app's cut of what you receive
  bool namesListed;            // a token name came from Jupiter's verified list (known_tokens.h)

  // kSwap only: SOL your wallet also sends to someone else in the same transaction (Jupiter
  // Wallet pays the network fee for you and takes it back like this), 0 = none.
  uint64_t extraLamports;
  uint8_t extraTo[32];

  // Someone else pays the network fee (the first signer isn't `from`). kSwap only.
  bool feePaidByOther;

  // A short public note the transaction carries (one SPL Memo instruction with no accounts),
  // e.g. "Sent with Tally & signed by Sigly". Like the Compute Budget, it moves no funds, so a
  // send with a note is still a plain send. Printable ASCII only: anything else shows as '?',
  // so a note can't hide look-alike letters. Empty = no note.
  char memo[kMaxMemoText + 4];

  // Programs the transaction talks to (Compute Budget and the note left out), for the
  // "unknown" screen.
  size_t programCount;   // how many distinct programs in total
  uint8_t programs[kMaxListedPrograms][32];
};

bool decodeTransaction(const uint8_t* message, size_t len, TxSummary* out);

// True when Sigly can't show what this does (anything but a SOL or token send, or bytes
// that aren't a transaction at all). Signing it is "blind signing": off unless the user
// turned it on in Settings.
inline bool needsBlindSigning(const TxSummary& tx) {
  return !(tx.valid && tx.kind != TxSummary::kUnknown);
}

// "0.01 SOL", "12.5 USDC", or "3 EPjF...Dt1v" for a token we don't know by name.
// A swap: "3.41231 JUP", or "up to 3.5 JUP" for an exact-out swap.
void txAmountText(const TxSummary& tx, char* out, size_t outSize);

// The token's name ("USDC") and true, or its short mint ("EPjF...Dt1v") and false when we
// don't know it: a made-up token can pick any name, so we never show one we didn't check.
// `listed` (optional): the name comes from Jupiter's verified list, not Sigly's own.
bool txTokenSymbol(const TxSummary& tx, char* out, size_t outSize, bool* listed = nullptr);

// One short line for a risk bit, for the screen ("Lets someone spend your tokens").
const char* riskText(TxRisk risk);

// "System Program", "Token Program", ... or nullptr if we don't know it.
const char* knownProgramName(const uint8_t id[32]);

// Solana address text (base58). out must hold 45 bytes (44 letters + the ending zero).
void base58Encode(const uint8_t key[32], char out[45]);
// Any length up to 64 bytes (a signature is 64 -> up to 88 letters). outSize must be >= 90.
void base58EncodeBytes(const uint8_t* data, size_t len, char* out, size_t outSize);

// "0.01" from 10,000,000 lamports. out must hold 24 bytes.
void formatSol(uint64_t lamports, char out[24]);

// The same for any token: "12.5" from 12,500,000 with 6 decimals. out must hold 24 bytes.
void formatUnits(uint64_t amount, uint8_t decimals, char out[24]);
