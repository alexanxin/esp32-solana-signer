#include "tx_decode.h"

#include "known_tokens.h"
#include "sha256.h"

#include <stdio.h>
#include <string.h>

namespace {

// Program ids are 32-byte public keys. These are the well-known ones, as raw bytes.
const uint8_t kSystemProgram[32] = {0};  // 11111111111111111111111111111111
const uint8_t kComputeBudget[32] = {
    0x03, 0x06, 0x46, 0x6f, 0xe5, 0x21, 0x17, 0x32, 0xff, 0xec, 0xad, 0xba, 0x72, 0xc3, 0x9b, 0xe7,
    0xbc, 0x8c, 0xe5, 0xbb, 0xc5, 0xf7, 0x12, 0x6b, 0x2c, 0x43, 0x9b, 0x3a, 0x40, 0x00, 0x00, 0x00};
const uint8_t kTokenProgram[32] = {
    0x06, 0xdd, 0xf6, 0xe1, 0xd7, 0x65, 0xa1, 0x93, 0xd9, 0xcb, 0xe1, 0x46, 0xce, 0xeb, 0x79, 0xac,
    0x1c, 0xb4, 0x85, 0xed, 0x5f, 0x5b, 0x37, 0x91, 0x3a, 0x8c, 0xf5, 0x85, 0x7e, 0xff, 0x00, 0xa9};

constexpr uint64_t kLamportsPerSignature = 5000;
constexpr uint64_t kDefaultUnitsPerInstruction = 200000;
constexpr uint64_t kMaxUnits = 1400000;

// A tiny cursor over the message bytes. Every read checks that the bytes are really there,
// so a broken or hostile message can never make us read past the end.
struct Reader {
  const uint8_t* p;
  size_t left;
  bool ok;

  uint8_t u8() {
    if (left < 1) { ok = false; return 0; }
    left--;
    return *p++;
  }
  const uint8_t* bytes(size_t n) {
    if (left < n) { ok = false; return nullptr; }
    const uint8_t* start = p;
    p += n;
    left -= n;
    return start;
  }
  // Solana's "compact-u16": 7 bits per byte, high bit = "another byte follows".
  uint16_t compactU16() {
    uint32_t value = 0;
    for (int shift = 0; shift < 21; shift += 7) {
      uint8_t b = u8();
      value |= (uint32_t)(b & 0x7f) << shift;
      if (!(b & 0x80)) break;
    }
    if (value > 0xffff) ok = false;
    return (uint16_t)value;
  }
};

uint64_t readLe(const uint8_t* p, int n) {  // little-endian: lowest byte first
  uint64_t v = 0;
  for (int i = n - 1; i >= 0; i--) v = (v << 8) | p[i];
  return v;
}

// ---- Reading a Jupiter swap ----
//
// Jupiter hides the two token names (the "mints") in lookup tables, which we can't open
// without the internet. But your two token accounts are in plain view, and a normal token
// account's address is not picked by anyone: it is worked out from a recipe,
//   sha256(your wallet + token program + mint + bump + ATA program + "ProgramDerivedAddress")
// (bump = the first number from 255 down that gives an address with no private key).
// So we try the recipe with each token we know. If it gives exactly your account's address,
// that account holds that token. A scammer can't fake this without breaking SHA-256.

// Anchor (the framework Jupiter is written in) starts every instruction with 8 bytes:
// the first 8 bytes of sha256("global:<instruction name>").
const uint8_t kSharedAccountsRouteV2[8] = {0xd1, 0x98, 0x53, 0x93, 0x7c, 0xfe, 0xd8, 0xe9};
const uint8_t kRouteV2[8] = {0xbb, 0x64, 0xfa, 0xcc, 0x31, 0xc4, 0xaf, 0x14};
// "Exact out": you name what you receive, Jupiter takes at most a set amount from you.
const uint8_t kSharedAccountsExactOutRouteV2[8] = {0x35, 0x60, 0xe5, 0xca, 0xd8, 0xbb, 0xfa, 0x18};
const uint8_t kExactOutRouteV2[8] = {0x9d, 0x8a, 0xb8, 0x52, 0x15, 0xf4, 0xf3, 0x24};

const uint8_t kAtaProgram[32] = {
    0x8c, 0x97, 0x25, 0x8f, 0x4e, 0x24, 0x89, 0xf1, 0xbb, 0x3d, 0x10, 0x29, 0x14, 0x8e, 0x0d, 0x83,
    0x0b, 0x5a, 0x13, 0x99, 0xda, 0xff, 0x10, 0x84, 0x04, 0x8e, 0x7b, 0xd8, 0xdb, 0xe9, 0xf8, 0x59};

// Base58 text -> 32 bytes. False if it isn't a 32-byte address.
bool base58Decode32(const char* text, uint8_t out[32]) {
  static const char kAlphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
  uint8_t num[32] = {0};  // big-endian number, built up digit by digit ("x58 + digit")
  size_t leadingOnes = 0;
  bool leading = true;
  for (const char* c = text; *c; c++) {
    const char* hit = strchr(kAlphabet, *c);
    if (hit == nullptr) return false;
    uint32_t carry = (uint32_t)(hit - kAlphabet);
    if (leading && carry == 0) { leadingOnes++; continue; }
    leading = false;
    for (int i = 31; i >= 0; i--) {
      carry += (uint32_t)num[i] * 58;
      num[i] = carry & 0xff;
      carry >>= 8;
    }
    if (carry) return false;  // too big for 32 bytes
  }
  size_t firstNonZero = 0;
  while (firstNonZero < 32 && num[firstNonZero] == 0) firstNonZero++;
  if (firstNonZero != leadingOnes) return false;  // each leading '1' must be a zero byte
  memcpy(out, num, 32);
  return true;
}

// Is `account` the token account the recipe gives for (owner, mint)?
bool isTokenAccountOf(const uint8_t account[32], const uint8_t owner[32], const uint8_t mint[32]) {
  static const char kMarker[] = "ProgramDerivedAddress";
  // The real bump is 255 for half of all addresses, 254 for a quarter, and so on: below
  // 240 happens about once in 130,000. Stopping there keeps a check of ~60 tokens fast; a
  // token we miss this way just shows as "can't read" (the safe side).
  for (int bump = 255; bump >= 240; bump--) {
    uint8_t b = (uint8_t)bump, hash[32];
    Sha256 s;
    sha256Init(&s);
    sha256Update(&s, owner, 32);
    sha256Update(&s, kTokenProgram, 32);
    sha256Update(&s, mint, 32);
    sha256Update(&s, &b, 1);
    sha256Update(&s, kAtaProgram, 32);
    sha256Update(&s, kMarker, sizeof kMarker - 1);
    sha256Final(&s, hash);
    if (memcmp(hash, account, 32) == 0) return true;
  }
  return false;
}

// Which well-known token does `owner`'s `account` hold? nullptr = none we know.
// `listed` = the name is from Jupiter's verified list (see known_tokens.h), not Sigly's own.
const char* tokenOfAccount(const uint8_t account[32], const uint8_t owner[32], uint8_t* decimals,
                           bool* wrappedSol, const char** mintOut, bool* listed) {
  const char *mintText, *symbol;
  uint8_t dec, mint[32];
  bool fromList;
  for (size_t i = 0; knownTokenAt(i, &mintText, &symbol, &dec, &fromList); i++) {
    if (!base58Decode32(mintText, mint)) continue;
    if (isTokenAccountOf(account, owner, mint)) {
      *decimals = dec;
      *listed = fromList;
      *mintOut = mintText;
      *wrappedSol = strcmp(symbol, "wSOL") == 0;
      return symbol;
    }
  }
  return nullptr;
}

// amount x (10000 + bps) / 10000, rounded up (0 = too big to say).
uint64_t plusBps(uint64_t amount, uint16_t bps) {
  uint64_t grow = 10000 + (uint64_t)bps;
  uint64_t whole = amount / 10000, rest = amount % 10000;
  if (whole > UINT64_MAX / grow) return 0;
  uint64_t v = whole * grow, extra = (rest * grow + 9999) / 10000;
  if (v > UINT64_MAX - extra) return 0;
  return v + extra;
}

// amount x (10000 - bps) / 10000, rounded down, without overflowing 64 bits.
uint64_t minusBps(uint64_t amount, uint16_t bps) {
  if (bps > 10000) return 0;
  uint64_t keep = 10000 - bps;
  return (amount / 10000) * keep + (amount % 10000) * keep / 10000;
}

}  // namespace

// More programs we can name (still "can't read" the transaction, but the user sees who it talks to).
const uint8_t kJupiterV6[32] = {0x04, 0x79, 0xd5, 0x5b, 0xf2, 0x31, 0xc0, 0x6e, 0xee, 0x74, 0xc5, 0x6e, 0xce, 0x68, 0x15, 0x07, 0xfd, 0xb1, 0xb2, 0xde, 0xa3, 0xf4, 0x8e, 0x51, 0x02, 0xb1, 0xcd, 0xa2, 0x56, 0xbc, 0x13, 0x8f};  // JUP6LkbZbjS1jKKwapdHNy74zcZ3tLUZoi5QNyVTaV4
const uint8_t kToken2022[32] = {0x06, 0xdd, 0xf6, 0xe1, 0xee, 0x75, 0x8f, 0xde, 0x18, 0x42, 0x5d, 0xbc, 0xe4, 0x6c, 0xcd, 0xda, 0xb6, 0x1a, 0xfc, 0x4d, 0x83, 0xb9, 0x0d, 0x27, 0xfe, 0xbd, 0xf9, 0x28, 0xd8, 0xa1, 0x8b, 0xfc};  // TokenzQdBNbLqP5VEhdkAS6EPFLC1PHnBqCXEpPxuEb
const uint8_t kAssociatedToken[32] = {0x8c, 0x97, 0x25, 0x8f, 0x4e, 0x24, 0x89, 0xf1, 0xbb, 0x3d, 0x10, 0x29, 0x14, 0x8e, 0x0d, 0x83, 0x0b, 0x5a, 0x13, 0x99, 0xda, 0xff, 0x10, 0x84, 0x04, 0x8e, 0x7b, 0xd8, 0xdb, 0xe9, 0xf8, 0x59};  // ATokenGPvbdGVxr1b2hvZbsiqW5xWH25efTNsLJA8knL
const uint8_t kDFlow[32] = {0xb5, 0xe3, 0x4a, 0x14, 0xe2, 0xbc, 0x73, 0x48, 0x69, 0x0e, 0xe1, 0xf5, 0xaf, 0x5d, 0xee, 0xd6, 0x55, 0x38, 0x40, 0xa3, 0x6d, 0xaa, 0xb8, 0x60, 0xb0, 0x50, 0x60, 0x73, 0xbd, 0xc0, 0x3c, 0x10};  // DF1ow4tspfHX9JwWJsAb9epbkA8hmpSEAtxXy1V27QBH (Phantom's swaps)
const uint8_t kMemo[32] = {0x05, 0x4a, 0x53, 0x5a, 0x99, 0x29, 0x21, 0x06, 0x4d, 0x24, 0xe8, 0x71, 0x60, 0xda, 0x38, 0x7c, 0x7c, 0x35, 0xb5, 0xdd, 0xbc, 0x92, 0xbb, 0x81, 0xe4, 0x1f, 0xa8, 0x40, 0x41, 0x05, 0x44, 0x8d};  // MemoSq4gqABAXKb96qnH8TysNcWxMyWCqXgDLGmfcHr

const char* knownProgramName(const uint8_t id[32]) {
  if (memcmp(id, kSystemProgram, 32) == 0) return "System Program";
  if (memcmp(id, kTokenProgram, 32) == 0) return "Token Program";
  if (memcmp(id, kComputeBudget, 32) == 0) return "Compute Budget";
  if (memcmp(id, kJupiterV6, 32) == 0) return "Jupiter Aggregator";
  if (memcmp(id, kToken2022, 32) == 0) return "Token-2022";
  if (memcmp(id, kAssociatedToken, 32) == 0) return "Associated Token";
  if (memcmp(id, kMemo, 32) == 0) return "Memo";
  if (memcmp(id, kDFlow, 32) == 0) return "DFlow";
  return nullptr;
}

bool decodeTransaction(const uint8_t* message, size_t len, TxSummary* out) {
  memset(out, 0, sizeof *out);
  out->kind = TxSummary::kUnknown;
  Reader r{message, len, true};

  // Header. A first byte with the top bit set means "versioned message" (v0).
  uint8_t first = r.u8();
  if (first & 0x80) {
    if ((first & 0x7f) != 0) return false;  // only v0 exists today
    out->versioned = true;
    first = r.u8();
  }
  uint8_t numSignatures = first;
  r.u8();  // read-only signed accounts (not needed here)
  r.u8();  // read-only unsigned accounts

  uint16_t numKeys = r.compactU16();
  const uint8_t* keys = r.bytes((size_t)numKeys * 32);
  r.bytes(32);  // recent blockhash
  uint16_t numInstructions = r.compactU16();
  if (!r.ok || numSignatures == 0 || numKeys == 0) return false;

  uint64_t unitPrice = 0;  // micro-lamports per compute unit
  uint64_t unitLimit = 0;  // 0 = not set
  size_t otherInstructions = 0;
  bool lookupNeeded = false;
  bool transferSeen = false;
  bool transferOk = false;
  bool memoSeen = false;

  // Token send: TransferChecked, and maybe the Associated Token program creating the
  // recipient's token account first. Indices into `keys`; -1 = not seen (or not readable).
  int tokenSends = 0, ataCreates = 0;
  int tSource = -1, tMint = -1, tDest = -1, tOwner = -1, tProgram = -1;
  int aAccount = -1, aWallet = -1, aMint = -1, aProgram = -1;

  // Jupiter swap (see "Reading a Jupiter swap"): the route instruction, plus the helpers
  // around it that we accept: creating your own token accounts, closing them back into your
  // wallet, wrapping SOL, and SOL sent from your wallet. Up to 4 of each; more = unknown.
  constexpr int kMaxHelpers = 4;
  int jupRoutes = 0, jupUser = -1, jupSource = -1, jupDest = -1;
  uint64_t jupIn = 0, jupQuoted = 0;  // exact out: jupIn = the amount out, jupQuoted = in
  bool jupExactOut = false;
  uint16_t jupSlippage = 0, jupFee = 0;
  int ataWallets[kMaxHelpers], closeAcc[kMaxHelpers], closeTo[kMaxHelpers], closeOwner[kMaxHelpers];
  int syncAcc[kMaxHelpers], sendFrom[kMaxHelpers], sendTo[kMaxHelpers];
  uint64_t sendLamports[kMaxHelpers];
  int nAta = 0, nClose = 0, nSync = 0, nSend = 0;
  bool helperUnreadable = false;  // a helper we'd accept, but with an account in a lookup table

  for (uint16_t i = 0; i < numInstructions; i++) {
    uint8_t programIndex = r.u8();
    uint16_t numAccounts = r.compactU16();
    const uint8_t* accounts = r.bytes(numAccounts);
    uint16_t dataLen = r.compactU16();
    const uint8_t* data = r.bytes(dataLen);
    if (!r.ok) return false;

    if (programIndex >= numKeys) {  // program comes from a lookup table: can't name it
      lookupNeeded = true;
      otherInstructions++;
      continue;
    }
    const uint8_t* program = keys + programIndex * 32;

    if (memcmp(program, kComputeBudget, 32) == 0) {
      if (dataLen == 5 && data[0] == 2) unitLimit = readLe(data + 1, 4);  // SetComputeUnitLimit
      if (dataLen == 9 && data[0] == 3) unitPrice = readLe(data + 1, 8);  // SetComputeUnitPrice
      continue;
    }

    // A note (SPL Memo): just text written into the transaction, like a sticker on a parcel.
    // With no accounts it can't touch any funds, so we read it and move on. Only one: a
    // second note, or a note that names accounts (it then checks they signed), counts as an
    // instruction we don't read.
    if (memcmp(program, kMemo, 32) == 0 && numAccounts == 0 && !memoSeen) {
      memoSeen = true;
      size_t n = dataLen > kMaxMemoText ? kMaxMemoText : dataLen;
      for (size_t k = 0; k < n; k++) {
        uint8_t ch = data[k];
        out->memo[k] = (ch >= 0x20 && ch <= 0x7e) ? (char)ch : '?';
      }
      out->memo[n] = '\0';
      if (dataLen > kMaxMemoText) strcat(out->memo, "...");
      continue;
    }

    otherInstructions++;

    if (memcmp(program, kJupiterV6, 32) == 0) {
      out->swapEngine = "Jupiter";
      jupRoutes++;
      // shared_accounts_route_v2: data = [8-byte name][id u8][in u64][quoted out u64]
      //   [slippage bps u16][platform fee bps u16][positive slippage bps u16][route plan...]
      //   accounts = [program authority, you, your source account, 2 x Jupiter's own,
      //               your destination account, ...]
      // route_v2: the same without `id`; accounts = [you, source, destination, source mint,
      //   destination mint, 2 x token program, other destination (or Jupiter = none), ...]
      // The exact-out twins have the same accounts; their two amounts are [out u64][quoted in u64].
      bool exactOut = dataLen >= 8 && (memcmp(data, kSharedAccountsExactOutRouteV2, 8) == 0 ||
                                       memcmp(data, kExactOutRouteV2, 8) == 0);
      bool shared = dataLen >= 8 && (memcmp(data, kSharedAccountsRouteV2, 8) == 0 ||
                                     memcmp(data, kSharedAccountsExactOutRouteV2, 8) == 0);
      bool plain = dataLen >= 8 && (memcmp(data, kRouteV2, 8) == 0 ||
                                    memcmp(data, kExactOutRouteV2, 8) == 0);
      size_t argsAt = shared ? 9 : 8;
      if ((shared && numAccounts >= 12) || (plain && numAccounts >= 10)) {
        if (dataLen >= argsAt + 22) {
          int u = shared ? accounts[1] : accounts[0];
          int src = shared ? accounts[2] : accounts[1];
          int dst = shared ? accounts[5] : accounts[2];
          bool noOtherDest = shared || accounts[7] == programIndex;  // output goes to `dst`
          if (u < numKeys && src < numKeys && dst < numKeys && noOtherDest) {
            jupUser = u;
            jupSource = src;
            jupDest = dst;
            jupExactOut = exactOut;
            jupIn = readLe(data + argsAt, 8);
            jupQuoted = readLe(data + argsAt + 8, 8);
            jupSlippage = (uint16_t)readLe(data + argsAt + 16, 2);
            jupFee = (uint16_t)readLe(data + argsAt + 18, 2);
          }
        }
      }
    }
    if (memcmp(program, kDFlow, 32) == 0) out->swapEngine = "DFlow";

    // Remember each distinct program, for the "unknown transaction" screen.
    bool listed = false;
    for (size_t k = 0; k < out->programCount && k < kMaxListedPrograms; k++) {
      if (memcmp(out->programs[k], program, 32) == 0) listed = true;
    }
    if (!listed) {
      if (out->programCount < kMaxListedPrograms) memcpy(out->programs[out->programCount], program, 32);
      out->programCount++;
    }

    // Red flags (see TxRisk). The first 4 bytes of System Program data say which instruction
    // it is; for the token programs it's the first byte.
    if (memcmp(program, kSystemProgram, 32) == 0 && dataLen >= 4) {
      uint32_t which = (uint32_t)readLe(data, 4);
      if (which == 1 || which == 10) out->risks |= kRiskAssign;  // Assign, AssignWithSeed
      if (which == 4) out->risks |= kRiskNonce;                    // AdvanceNonceAccount
      if (which == 7) out->risks |= kRiskAuthority;                // AuthorizeNonceAccount
    }
    if ((memcmp(program, kTokenProgram, 32) == 0 || memcmp(program, kToken2022, 32) == 0) &&
        dataLen >= 1) {
      if (data[0] == 4 || data[0] == 13) out->risks |= kRiskApprove;  // Approve, ApproveChecked
      if (data[0] == 6) out->risks |= kRiskAuthority;                 // SetAuthority
    }

    bool tokenProgram = memcmp(program, kTokenProgram, 32) == 0 || memcmp(program, kToken2022, 32) == 0;

    // Token "TransferChecked": data = [12][amount u64][decimals u8],
    // accounts = [source token account, mint, destination token account, owner].
    // Extra accounts after the owner are a multisig's signers or a Token-2022 "transfer
    // hook" (a program that runs during the send): we don't claim to read those. The one
    // exception is the owner repeated, which Phantom adds and which changes nothing.
    if (tokenProgram && dataLen == 10 && data[0] == 12) {
      tokenSends++;
      bool onlyOwnerRepeated = numAccounts >= 4;
      for (uint16_t a = 4; a < numAccounts; a++) {
        if (accounts[a] != accounts[3]) onlyOwnerRepeated = false;
      }
      if (onlyOwnerRepeated && accounts[0] < numKeys && accounts[1] < numKeys &&
          accounts[2] < numKeys && accounts[3] < numKeys) {
        out->tokenAmount = readLe(data + 1, 8);
        out->decimals = data[9];
        tSource = accounts[0];
        tMint = accounts[1];
        tDest = accounts[2];
        tOwner = accounts[3];
        tProgram = programIndex;
      }
    }

    // Associated Token "Create" (data empty or [0]) or "CreateIdempotent" ([1]):
    // accounts = [payer, new token account, wallet, mint, System, token program].
    // The program refuses (and the whole transaction fails) unless the token account really
    // is that wallet's account for that mint. So when the send goes to this account, we
    // know whose wallet receives it.
    if (memcmp(program, kAssociatedToken, 32) == 0 && (dataLen == 0 || (dataLen == 1 && data[0] <= 1))) {
      ataCreates++;
      if (numAccounts >= 6 && accounts[1] < numKeys && accounts[2] < numKeys &&
          accounts[3] < numKeys && accounts[5] < numKeys) {
        aAccount = accounts[1];
        aWallet = accounts[2];
        aMint = accounts[3];
        aProgram = accounts[5];
      }
    }

    // Swap helpers (only used when this turns out to be a Jupiter swap).
    if (memcmp(program, kAssociatedToken, 32) == 0 && (dataLen == 0 || (dataLen == 1 && data[0] <= 1))) {
      if (numAccounts >= 3 && accounts[2] < numKeys && nAta < kMaxHelpers) ataWallets[nAta++] = accounts[2];
      else helperUnreadable = true;
    }
    if (tokenProgram && dataLen == 1 && data[0] == 9) {  // CloseAccount [account, send rent to, owner]
      if (numAccounts == 3 && accounts[0] < numKeys && accounts[1] < numKeys && accounts[2] < numKeys &&
          nClose < kMaxHelpers) {
        closeAcc[nClose] = accounts[0];
        closeTo[nClose] = accounts[1];
        closeOwner[nClose++] = accounts[2];
      } else {
        helperUnreadable = true;
      }
    }
    if (tokenProgram && dataLen == 1 && data[0] == 17) {  // SyncNative [account]: "count the SOL in it"
      if (numAccounts == 1 && accounts[0] < numKeys && nSync < kMaxHelpers) syncAcc[nSync++] = accounts[0];
      else helperUnreadable = true;
    }
    if (memcmp(program, kSystemProgram, 32) == 0 && dataLen == 12 && readLe(data, 4) == 2) {
      if (numAccounts == 2 && accounts[0] < numKeys && accounts[1] < numKeys && nSend < kMaxHelpers) {
        sendFrom[nSend] = accounts[0];
        sendTo[nSend] = accounts[1];
        sendLamports[nSend++] = readLe(data + 4, 8);
      } else {
        helperUnreadable = true;
      }
    }

    // System Program "Transfer": data = [2,0,0,0][lamports u64], accounts = [from, to].
    if (memcmp(program, kSystemProgram, 32) == 0 && dataLen == 12 && readLe(data, 4) == 2 &&
        numAccounts == 2) {
      transferSeen = true;
      if (accounts[0] < numKeys && accounts[1] < numKeys) {
        out->lamports = readLe(data + 4, 8);
        memcpy(out->from, keys + accounts[0] * 32, 32);
        memcpy(out->to, keys + accounts[1] * 32, 32);
        transferOk = true;
      }
    }
  }
  if (!r.ok) return false;
  out->valid = true;

  // A SOL transfer only if the transfer is the ONE thing this transaction does.
  if (transferSeen && transferOk && otherInstructions == 1 && !lookupNeeded) {
    out->kind = TxSummary::kSolTransfer;
  }

  // A token send: one TransferChecked, alone or after creating the recipient's account.
  auto sameKey = [&](int a, int b) { return memcmp(keys + a * 32, keys + b * 32, 32) == 0; };
  if (!lookupNeeded && tokenSends == 1 && tSource >= 0) {
    bool alone = otherInstructions == 1;
    bool withCreate = otherInstructions == 2 && ataCreates == 1 && aAccount >= 0 &&
                      sameKey(aAccount, tDest) && sameKey(aMint, tMint) && sameKey(aProgram, tProgram);
    if (alone || withCreate) {
      out->kind = TxSummary::kTokenTransfer;
      memcpy(out->mint, keys + tMint * 32, 32);
      memcpy(out->from, keys + tOwner * 32, 32);
      memcpy(out->to, keys + (withCreate ? aWallet : tDest) * 32, 32);
      out->toIsTokenAccount = !withCreate;
    }
  }

  // A Jupiter swap: one route, nothing but the accepted helpers around it, and both of your
  // token accounts proven to hold tokens we know.
  if (!lookupNeeded && !helperUnreadable && jupRoutes == 1 && jupUser >= 0 && jupUser < numSignatures &&
      (out->risks & ~kRiskHighFee) == 0 &&
      otherInstructions == (size_t)(1 + nAta + nClose + nSync + nSend)) {
    const uint8_t* user = keys + jupUser * 32;
    auto isUser = [&](int k) { return sameKey(k, jupUser); };
    bool ok = true;
    for (int i = 0; i < nAta; i++) ok = ok && isUser(ataWallets[i]);  // only your own accounts
    bool destClosed = false, sourceClosed = false;
    for (int i = 0; i < nClose; i++) {  // closing your swap accounts, the SOL back to you
      bool mine = sameKey(closeAcc[i], jupSource) || sameKey(closeAcc[i], jupDest);
      ok = ok && mine && isUser(closeTo[i]) && isUser(closeOwner[i]);
      if (sameKey(closeAcc[i], jupDest)) destClosed = true;
      if (sameKey(closeAcc[i], jupSource)) sourceClosed = true;
    }
    for (int i = 0; i < nSync; i++) ok = ok && sameKey(syncAcc[i], jupSource);
    bool wrapped = false;
    int extras = 0;
    for (int i = 0; i < nSend; i++) {
      ok = ok && isUser(sendFrom[i]);
      if (sameKey(sendTo[i], jupSource)) {
        wrapped = true;  // SOL into your own wrapped-SOL account, to swap it
      } else {
        extras++;
        out->extraLamports = sendLamports[i];
        memcpy(out->extraTo, keys + sendTo[i] * 32, 32);
      }
    }
    ok = ok && extras <= 1;

    uint8_t inDec = 0, outDec = 0;
    bool inSol = false, outSol = false;
    const char *inMint = nullptr, *outMint = nullptr;
    bool inListed = false, outListed = false;
    const char* inSym =
        ok ? tokenOfAccount(keys + jupSource * 32, user, &inDec, &inSol, &inMint, &inListed) : nullptr;
    const char* outSym =
        inSym ? tokenOfAccount(keys + jupDest * 32, user, &outDec, &outSol, &outMint, &outListed) : nullptr;
    if (inSym && outSym) {
      out->kind = TxSummary::kSwap;
      memcpy(out->from, user, 32);
      out->swapInDecimals = inDec;
      out->swapInMint = inMint;
      out->swapOutMint = outMint;
      out->swapInSymbol = inSol && (wrapped || sourceClosed) ? "SOL" : inSym;
      out->swapOutDecimals = outDec;
      out->swapOutSymbol = outSol && destClosed ? "SOL" : outSym;
      out->slippageBps = jupSlippage;
      out->platformFeeBps = jupFee;
      out->exactOut = jupExactOut;
      out->namesListed = inListed || outListed;
      if (!jupExactOut) {
        // You give exactly jupIn. The least you get: quoted minus slippage, and minus the
        // app's fee too in case it is taken after the slippage check. Rather promise too
        // little than too much.
        out->swapInAmount = jupIn;
        out->swapInQuoted = jupIn;
        out->swapOutQuoted = jupQuoted;
        out->swapOutMin = minusBps(minusBps(jupQuoted, jupSlippage), jupFee);
      } else {
        // You get the named amount (minus the app's fee, in case it is taken from it), and
        // give at most the quoted amount plus slippage (plus the fee, in case it is taken
        // from what you give). Both sides counted the careful way.
        out->swapInQuoted = jupQuoted;
        out->swapInAmount = plusBps(plusBps(jupQuoted, jupSlippage), jupFee);
        out->swapOutQuoted = jupIn;
        out->swapOutMin = minusBps(jupIn, jupFee);
        if (out->swapInAmount == 0) out->kind = TxSummary::kUnknown;  // numbers too big to trust
      }
      out->feePaidByOther = jupUser != 0;
    } else {
      out->extraLamports = 0;
    }
  }

  // Fee = 5000 lamports per signature + priority fee (price x units, price in micro-lamports).
  if (unitLimit == 0) unitLimit = otherInstructions * kDefaultUnitsPerInstruction;
  if (unitLimit > kMaxUnits) unitLimit = kMaxUnits;
  uint64_t priority = (unitPrice * unitLimit + 999999) / 1000000;  // round up, like the network
  out->feeLamports = numSignatures * kLamportsPerSignature + priority;
  if (out->feeLamports > kHighFeeLamports) out->risks |= kRiskHighFee;
  return true;
}

const char* riskText(TxRisk risk) {
  switch (risk) {
    case kRiskApprove: return "Lets someone else spend your tokens";
    case kRiskAuthority: return "Hands control of an account to someone";
    case kRiskAssign: return "Gives your account to another program";
    case kRiskNonce: return "Never expires: can be sent much later";
    case kRiskHighFee: return "Very high network fee";
  }
  return "";
}

void base58EncodeBytes(const uint8_t* data, size_t len, char* out, size_t outSize) {
  static const char kAlphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
  if (len > 64 || outSize < 90) {  // 64 bytes need at most 88 letters + the ending zero
    if (outSize > 0) out[0] = '\0';
    return;
  }
  uint8_t digits[90] = {0};  // base-58 digits, lowest first
  size_t count = 0;
  for (size_t i = 0; i < len; i++) {  // "multiply by 256 and add the next byte", in base 58
    uint32_t carry = data[i];
    for (size_t j = 0; j < count; j++) {
      carry += (uint32_t)digits[j] << 8;
      digits[j] = carry % 58;
      carry /= 58;
    }
    while (carry) {
      digits[count++] = carry % 58;
      carry /= 58;
    }
  }
  size_t n = 0;
  for (size_t i = 0; i < len && data[i] == 0; i++) out[n++] = '1';  // each leading zero byte = '1'
  for (size_t j = count; j > 0; j--) out[n++] = kAlphabet[digits[j - 1]];
  out[n] = '\0';
}

void base58Encode(const uint8_t key[32], char out[45]) {
  char buf[90];
  base58EncodeBytes(key, 32, buf, sizeof buf);
  memcpy(out, buf, 45);  // a 32-byte key is at most 44 letters
  out[44] = '\0';
}

void formatUnits(uint64_t amount, uint8_t decimals, char out[24]) {
  if (decimals > 19) decimals = 19;  // a u64 has at most 20 digits
  uint64_t scale = 1;
  for (uint8_t i = 0; i < decimals; i++) scale *= 10;
  uint64_t whole = amount / scale;
  uint64_t frac = amount % scale;
  if (decimals == 0 || frac == 0) {
    snprintf(out, 24, "%llu", (unsigned long long)whole);
    return;
  }
  char fracText[24];
  snprintf(fracText, sizeof fracText, "%0*llu", (int)decimals, (unsigned long long)frac);
  for (int i = decimals - 1; i > 0 && fracText[i] == '0'; i--) fracText[i] = '\0';  // drop trailing zeros
  // At most 22 letters (a u64 has 20 digits, plus "0."), but the compiler can't know
  // that, so we build it in a bigger buffer and copy.
  char full[48];
  snprintf(full, sizeof full, "%llu.%s", (unsigned long long)whole, fracText);
  size_t n = strlen(full);
  if (n > 23) n = 23;
  memcpy(out, full, n);
  out[n] = '\0';
}

bool txTokenSymbol(const TxSummary& tx, char* out, size_t outSize, bool* listed) {
  char mint[45];
  base58Encode(tx.mint, mint);
  bool fromList = false;
  const char* symbol = knownTokenSymbol(mint, &fromList);
  if (listed) *listed = symbol != nullptr && fromList;
  if (symbol != nullptr) {
    snprintf(out, outSize, "%s", symbol);
    return true;
  }
  size_t len = strlen(mint);
  snprintf(out, outSize, "%.4s...%s", mint, mint + (len > 4 ? len - 4 : 0));
  return false;
}

void txAmountText(const TxSummary& tx, char* out, size_t outSize) {
  char amount[24];
  if (tx.kind == TxSummary::kSwap) {
    formatUnits(tx.swapInAmount, tx.swapInDecimals, amount);
    snprintf(out, outSize, "%s%s %s", tx.exactOut ? "up to " : "", amount, tx.swapInSymbol);
    return;
  }
  if (tx.kind == TxSummary::kTokenTransfer) {
    char symbol[24];
    formatUnits(tx.tokenAmount, tx.decimals, amount);
    txTokenSymbol(tx, symbol, sizeof symbol);
    snprintf(out, outSize, "%s %s", amount, symbol);
    return;
  }
  formatSol(tx.lamports, amount);
  snprintf(out, outSize, "%s SOL", amount);
}

void formatSol(uint64_t lamports, char out[24]) {
  uint64_t whole = lamports / 1000000000ull;
  uint64_t frac = lamports % 1000000000ull;
  if (frac == 0) {
    snprintf(out, 24, "%llu", (unsigned long long)whole);
    return;
  }
  char fracText[10];
  snprintf(fracText, sizeof fracText, "%09llu", (unsigned long long)frac);
  for (int i = 8; i > 0 && fracText[i] == '0'; i--) fracText[i] = '\0';  // drop trailing zeros
  snprintf(out, 24, "%llu.%s", (unsigned long long)whole, fracText);
}
