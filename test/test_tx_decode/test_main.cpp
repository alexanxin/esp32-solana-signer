// Runs on your computer, no board needed:  pio test -e native
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <vector>

#include "known_tokens.h"
#include "tx_decode.h"

// Public key of the PUBLIC test phrase "abandon ... about", 44'/501'/0'/0' (devnet only).
static const uint8_t kPayer[32] = {0xf0, 0x36, 0x27, 0x62, 0x46, 0xa7, 0x5b, 0x9d, 0xe3, 0x34, 0x9e,
                                   0xd4, 0x2b, 0x15, 0xe2, 0x32, 0xf6, 0x51, 0x8f, 0xc2, 0x0f, 0x5f,
                                   0xcd, 0x4f, 0x1d, 0x64, 0xe8, 0x1f, 0x9b, 0xd2, 0x58, 0xf7};
static const uint8_t kComputeBudget[32] = {
    0x03, 0x06, 0x46, 0x6f, 0xe5, 0x21, 0x17, 0x32, 0xff, 0xec, 0xad, 0xba, 0x72, 0xc3, 0x9b, 0xe7,
    0xbc, 0x8c, 0xe5, 0xbb, 0xc5, 0xf7, 0x12, 0x6b, 0x2c, 0x43, 0x9b, 0x3a, 0x40, 0x00, 0x00, 0x00};
static const uint8_t kTokenProgram[32] = {
    0x06, 0xdd, 0xf6, 0xe1, 0xd7, 0x65, 0xa1, 0x93, 0xd9, 0xcb, 0xe1, 0x46, 0xce, 0xeb, 0x79, 0xac,
    0x1c, 0xb4, 0x85, 0xed, 0x5f, 0x5b, 0x37, 0x91, 0x3a, 0x8c, 0xf5, 0x85, 0x7e, 0xff, 0x00, 0xa9};

using Bytes = std::vector<uint8_t>;

static void add(Bytes& m, const uint8_t* p, size_t n) { m.insert(m.end(), p, p + n); }
static void addLe(Bytes& m, uint64_t v, int n) {
  for (int i = 0; i < n; i++) m.push_back((v >> (8 * i)) & 0xff);
}

// Same shape as the transfer Phantom sent us on 2026-11-26: priority price, unit limit,
// then a 0.01 SOL System transfer. keys: payer, recipient, System, ComputeBudget[, Token].
static Bytes phantomTransfer(bool versioned, bool extraTokenInstruction) {
  Bytes m;
  if (versioned) m.push_back(0x80);
  m.push_back(1);  // signatures
  m.push_back(0);
  m.push_back(extraTokenInstruction ? 3 : 2);
  m.push_back(extraTokenInstruction ? 5 : 4);  // number of keys
  add(m, kPayer, 32);
  uint8_t recipient[32];
  memset(recipient, 0x11, 32);
  add(m, recipient, 32);
  uint8_t system[32] = {0};
  add(m, system, 32);
  add(m, kComputeBudget, 32);
  if (extraTokenInstruction) add(m, kTokenProgram, 32);
  uint8_t blockhash[32];
  memset(blockhash, 0xaa, 32);
  add(m, blockhash, 32);

  m.push_back(extraTokenInstruction ? 4 : 3);  // instructions
  m.push_back(3); m.push_back(0); m.push_back(9); m.push_back(3); addLe(m, 150000000, 8);
  m.push_back(3); m.push_back(0); m.push_back(5); m.push_back(2); addLe(m, 500, 4);
  m.push_back(2); m.push_back(2); m.push_back(0); m.push_back(1);
  m.push_back(12); addLe(m, 2, 4); addLe(m, 10000000, 8);
  if (extraTokenInstruction) { m.push_back(4); m.push_back(1); m.push_back(0); m.push_back(1); m.push_back(9); }
  if (versioned) m.push_back(0);  // no address lookup tables
  return m;
}

// One instruction to one program, with the payer as its only account.
// keys: payer, program[, ComputeBudget]. `unitPrice` > 0 adds a priority fee (500 000 units).
static Bytes singleInstruction(const uint8_t program[32], const Bytes& data, uint64_t unitPrice = 0) {
  Bytes m;
  m.push_back(1);
  m.push_back(0);
  m.push_back(unitPrice ? 2 : 1);
  m.push_back(unitPrice ? 3 : 2);
  add(m, kPayer, 32);
  add(m, program, 32);
  if (unitPrice) add(m, kComputeBudget, 32);
  uint8_t blockhash[32];
  memset(blockhash, 0xaa, 32);
  add(m, blockhash, 32);
  m.push_back(unitPrice ? 3 : 1);
  if (unitPrice) {
    m.push_back(2); m.push_back(0); m.push_back(9); m.push_back(3); addLe(m, unitPrice, 8);
    m.push_back(2); m.push_back(0); m.push_back(5); m.push_back(2); addLe(m, 500000, 4);
  }
  m.push_back(1); m.push_back(1); m.push_back(0);
  m.push_back((uint8_t)data.size());
  m.insert(m.end(), data.begin(), data.end());
  return m;
}

static const uint8_t kUsdcMint[32] = {
    0xc6, 0xfa, 0x7a, 0xf3, 0xbe, 0xdb, 0xad, 0x3a, 0x3d, 0x65, 0xf3, 0x6a, 0xab, 0xc9, 0x74, 0x31,
    0xb1, 0xbb, 0xe4, 0xc2, 0xd2, 0xf6, 0xe0, 0xe4, 0x7c, 0xa6, 0x02, 0x03, 0x45, 0x2f, 0x5d, 0x61};
static const uint8_t kAtaProgram[32] = {
    0x8c, 0x97, 0x25, 0x8f, 0x4e, 0x24, 0x89, 0xf1, 0xbb, 0x3d, 0x10, 0x29, 0x14, 0x8e, 0x0d, 0x83,
    0x0b, 0x5a, 0x13, 0x99, 0xda, 0xff, 0x10, 0x84, 0x04, 0x8e, 0x7b, 0xd8, 0xdb, 0xe9, 0xf8, 0x59};

// A USDC send, shaped like wallets build them: [create the recipient's token account],
// then TransferChecked. keys: 0 payer, 1 my USDC account, 2 their USDC account,
// 3 their wallet, 4 USDC mint, 5 System, 6 Token, 7 Associated Token.
struct TokenSendShape {
  bool create = true;         // add CreateIdempotent before the send
  bool createOther = false;   // ...but for a DIFFERENT token account than the send's
  bool hookAccount = false;   // a 5th account on TransferChecked (transfer hook / multisig)
  bool ownerRepeated = false; // the owner again as a 5th account (Phantom does this)
  bool mintFromTable = false; // mint index points past the keys (address lookup table)
  bool versioned = false;
};
static Bytes tokenSend(const TokenSendShape& o) {
  Bytes m;
  if (o.versioned) m.push_back(0x80);
  m.push_back(1);
  m.push_back(0);
  m.push_back(5);  // read-only unsigned: wallet, mint, and the 3 programs
  m.push_back(8);
  add(m, kPayer, 32);
  uint8_t k[32];
  memset(k, 0x21, 32); add(m, k, 32);
  memset(k, 0x22, 32); add(m, k, 32);
  memset(k, 0x33, 32); add(m, k, 32);
  add(m, kUsdcMint, 32);
  memset(k, 0, 32); add(m, k, 32);
  add(m, kTokenProgram, 32);
  add(m, kAtaProgram, 32);
  memset(k, 0xaa, 32); add(m, k, 32);  // blockhash
  m.push_back(o.create ? 2 : 1);
  if (o.create) {  // CreateIdempotent: payer, account, wallet, mint, System, Token
    m.push_back(7); m.push_back(6);
    m.push_back(0); m.push_back(o.createOther ? 1 : 2); m.push_back(3); m.push_back(4);
    m.push_back(5); m.push_back(6);
    m.push_back(1); m.push_back(1);
  }
  // TransferChecked 12.5 USDC: source, mint, destination, owner
  m.push_back(6); m.push_back(o.hookAccount || o.ownerRepeated ? 5 : 4);
  m.push_back(1); m.push_back(o.mintFromTable ? 9 : 4); m.push_back(2); m.push_back(0);
  if (o.hookAccount) m.push_back(3);
  if (o.ownerRepeated) m.push_back(0);
  m.push_back(10); m.push_back(12); addLe(m, 12500000, 8); m.push_back(6);
  if (o.versioned) m.push_back(0);
  return m;
}


static const uint8_t kMemoProgram[32] = {
    0x05, 0x4a, 0x53, 0x5a, 0x99, 0x29, 0x21, 0x06, 0x4d, 0x24, 0xe8, 0x71, 0x60, 0xda, 0x38, 0x7c,
    0x7c, 0x35, 0xb5, 0xdd, 0xbc, 0x92, 0xbb, 0x81, 0xe4, 0x1f, 0xa8, 0x40, 0x41, 0x05, 0x44, 0x8d};

// What Tally builds for a Sigly send: a 0.01 SOL transfer, then a note.
// keys: 0 payer, 1 recipient, 2 System, 3 Memo. `memoAccounts` = accounts on the note.
static Bytes transferWithNote(const char* note, int notes = 1, int memoAccounts = 0) {
  Bytes m;
  m.push_back(1); m.push_back(0); m.push_back(2);
  m.push_back(4);
  add(m, kPayer, 32);
  uint8_t k[32];
  memset(k, 0x11, 32); add(m, k, 32);
  memset(k, 0, 32); add(m, k, 32);
  add(m, kMemoProgram, 32);
  memset(k, 0xaa, 32); add(m, k, 32);
  m.push_back((uint8_t)(1 + notes));
  m.push_back(2); m.push_back(2); m.push_back(0); m.push_back(1);
  m.push_back(12); addLe(m, 2, 4); addLe(m, 10000000, 8);
  for (int i = 0; i < notes; i++) {
    m.push_back(3); m.push_back((uint8_t)memoAccounts);
    for (int a = 0; a < memoAccounts; a++) m.push_back(0);
    size_t n = strlen(note);
    m.push_back((uint8_t)n);
    m.insert(m.end(), note, note + n);
  }
  return m;
}

void test_send_with_note_is_still_a_send(void) {
  Bytes m = transferWithNote("Sent with Tally & signed by Sigly");
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSolTransfer, s.kind);
  TEST_ASSERT_EQUAL_UINT64(10000000, s.lamports);
  TEST_ASSERT_EQUAL_STRING("Sent with Tally & signed by Sigly", s.memo);
  TEST_ASSERT_EQUAL(1, (int)s.programCount);  // the note isn't listed as a program
  TEST_ASSERT_EQUAL_UINT64(5000, s.feeLamports);
}

void test_send_without_note_has_empty_memo(void) {
  Bytes m = phantomTransfer(false, false);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL_STRING("", s.memo);
}

void test_note_is_cleaned_and_cut(void) {
  Bytes m = transferWithNote("caf\xC3\xA9 \x01ok");
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL_STRING("caf?? ?ok", s.memo);

  m = transferWithNote("0123456789012345678901234567890123456789XYZ");  // 43 letters
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSolTransfer, s.kind);
  TEST_ASSERT_EQUAL_STRING("0123456789012345678901234567890123456789...", s.memo);
}

void test_odd_notes_stay_unknown(void) {
  TxSummary s;
  Bytes two = transferWithNote("a", 2);
  TEST_ASSERT_TRUE(decodeTransaction(two.data(), two.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
  Bytes withAccount = transferWithNote("a", 1, 1);
  TEST_ASSERT_TRUE(decodeTransaction(withAccount.data(), withAccount.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
}

static uint8_t risksOf(const Bytes& m) {
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  return s.risks;
}

static void test_token_send_with_create_shows_wallet() {
  TokenSendShape o;
  Bytes m = tokenSend(o);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kTokenTransfer, s.kind);
  TEST_ASSERT_EQUAL_UINT64(12500000, s.tokenAmount);
  TEST_ASSERT_EQUAL_UINT8(6, s.decimals);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kUsdcMint, s.mint, 32);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kPayer, s.from, 32);
  TEST_ASSERT_EQUAL_HEX8(0x33, s.to[0]);  // their wallet, not their token account
  TEST_ASSERT_FALSE(s.toIsTokenAccount);
  TEST_ASSERT_FALSE(needsBlindSigning(s));
  char text[48];
  txAmountText(s, text, sizeof text);
  TEST_ASSERT_EQUAL_STRING("12.5 USDC", text);
}

static void test_token_send_alone_shows_token_account() {
  TokenSendShape o;
  o.create = false;
  o.versioned = true;
  Bytes m = tokenSend(o);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kTokenTransfer, s.kind);
  TEST_ASSERT_EQUAL_HEX8(0x22, s.to[0]);
  TEST_ASSERT_TRUE(s.toIsTokenAccount);
}

// Phantom's devnet USDC send (captured 2026-11-28): no account create, and the owner
// listed twice on TransferChecked.
static void test_phantom_token_send_with_owner_twice() {
  TokenSendShape o;
  o.create = false;
  o.ownerRepeated = true;
  Bytes m = tokenSend(o);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kTokenTransfer, s.kind);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kPayer, s.from, 32);
  TEST_ASSERT_TRUE(s.toIsTokenAccount);
}

// A swap through DFlow (Phantom's swap engine): named, but still unknown and blind.
static void test_dflow_swap_is_named_but_unknown() {
  static const uint8_t kDFlowId[32] = {
      0xb5, 0xe3, 0x4a, 0x14, 0xe2, 0xbc, 0x73, 0x48, 0x69, 0x0e, 0xe1, 0xf5, 0xaf, 0x5d, 0xee, 0xd6,
      0x55, 0x38, 0x40, 0xa3, 0x6d, 0xaa, 0xb8, 0x60, 0xb0, 0x50, 0x60, 0x73, 0xbd, 0xc0, 0x3c, 0x10};
  Bytes data = {0x41, 0x4b, 0x3f, 0x4c, 0xeb, 0x5b, 0x5b, 0x88};  // Anchor "swap2"
  Bytes m = singleInstruction(kDFlowId, data);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
  TEST_ASSERT_TRUE(needsBlindSigning(s));
  TEST_ASSERT_EQUAL_STRING("DFlow", s.swapEngine);
  TEST_ASSERT_EQUAL_STRING("DFlow", knownProgramName(kDFlowId));
  // A plain send has no swap engine.
  Bytes plain = phantomTransfer(false, false);
  TEST_ASSERT_TRUE(decodeTransaction(plain.data(), plain.size(), &s));
  TEST_ASSERT_NULL(s.swapEngine);
}

static void test_token_send_odd_shapes_stay_unknown() {
  TokenSendShape other;
  other.createOther = true;  // creates one account, sends to another: don't guess
  TokenSendShape hook;
  hook.hookAccount = true;
  TokenSendShape table;
  table.mintFromTable = true;
  table.versioned = true;
  for (const TokenSendShape& o : {other, hook, table}) {
    Bytes m = tokenSend(o);
    TxSummary s;
    TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
    TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
    TEST_ASSERT_TRUE(needsBlindSigning(s));
  }
}

// A real swap from Jupiter Wallet on mainnet (28 Nov 2026): 3.41231 JUP for SOL. Jupiter
// Wallet pays the network fee and takes 0.00148844 SOL back from you for it.
static const char kJupiterWalletSwap[] =
    "80020006100a23f2d6e7b5cac4f96b9c19e347ca7026a941f08317a164a1a28a4149decb48df4674dd17fe7827ce6ed1"
    "e1eb126db25c8ac5e6bb0c1686b085898f7845c8b24e90523fae14d9854e120ae1e965798c21d492ce4fe13052a87e81"
    "ce0973e3e95b64f3555d22a6a5599c708ca9fc81d2333f8a65fa46f473abf32bce95971c1c753f603f53a2d3dad59054"
    "f11021b69c163e425c0f22e4d699c3b4b1e196593188e0dff15bf005329490827f63d1227f476aa616611d523d938ffd"
    "245a4cdf838a76d3ac51c7b2c9a8e6846091622a87f5d2ed7bd0285ff49f0b21dc9aba878c9269021c4dec62c302a0e5"
    "fb585f5f6a091a339246fbdde4c3adcfc20fcf411db3c97beaebac4f6ff9709ee105a02699d6137891bd9d76c867a271"
    "5d77a8792cd7e2be7d16ba396a0413735460a8f4d276b14d833c665f78f15a3f5ba9f426070000000000000000000000"
    "000000000000000000000000000000000000000000359b6388b82451826cbb83bb94217af9658608629f81634f0a2449"
    "de6b509c768c97258f4e2489f1bb3d1029148e0d830b5a1399daff1084048e7bd8dbe9f8590306466fe5211732ffecad"
    "ba72c39be7bc8ce5bbc5f7126b2c439b3a400000000479d55bf231c06eee74c56ece681507fdb1b2dea3f48e5102b1cd"
    "a256bc138f06ddf6e1d765a193d9cbe146ceeb79ac1cb485ed5f5b37913a8cf5857eff00a9c9d83cd3d7f69458ebb68d"
    "f3a151f3c8ef9cd9d949d305a5bd43a5fde9458ad2060d000502d19904000d000903e62e0000000000000c0600090133"
    "0a0f01010e4f31010702150936330f0f2f0e05380f0f37312436330227152322252126351d02081f181a17191e1b1c20"
    "31340f0e0e2e312d1308161214100f061104030e3a2b3b2a2c28291615310f330f30390b3239d19853937cfed8e90856"
    "11340000000000da76ae00000000002c010e000000040000002f01007a0e000413961800021a10270203c3102703040f"
    "0309010101090a0201000c0200000038b616000000000005140585d7c195e304c3ce951bdd51c029c2e76648fe128027"
    "053cb8cee0a9637b05827e815880027d5a29bf95072a4fbf04df717593e738bccc21272815c2471a80d9f9f555b0d484"
    "250220310500280b0117469ccb0cd1a2ca8e6e607b859280734b468b730a8f1122a98a06930e5d5c29ac0a4c454b4d48"
    "504643444e024a4f76f0a91046734f7c08146f763b12935ea5d26acc898adab2062ab6b9ab5c1d12073531363d383339"
    "033a3b37a9b693d4678ff180837b59a2d45ce1c1d370f048d565bcacb7c22f1f3c602d140539413f3740033d3e38";

static Bytes fromHex(const char* h) {
  Bytes b;
  for (; h[0] && h[1]; h += 2) {
    unsigned v;
    sscanf(h, "%2x", &v);
    b.push_back((uint8_t)v);
  }
  return b;
}

static void test_jupiter_wallet_swap_is_read() {
  Bytes m = fromHex(kJupiterWalletSwap);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSwap, s.kind);
  TEST_ASSERT_FALSE(needsBlindSigning(s));
  TEST_ASSERT_EQUAL_STRING("Jupiter", s.swapEngine);
  char buf[48];
  txAmountText(s, buf, sizeof buf);
  TEST_ASSERT_EQUAL_STRING("3.41231 JUP", buf);
  TEST_ASSERT_EQUAL_STRING("SOL", s.swapOutSymbol);  // wrapped SOL, closed back into the wallet
  TEST_ASSERT_EQUAL_UINT64(11433690, s.swapOutQuoted);
  TEST_ASSERT_EQUAL(300, s.slippageBps);
  TEST_ASSERT_EQUAL(14, s.platformFeeBps);
  // 11433690 - 3% = 11090679, then - 0.14% = 11075152
  TEST_ASSERT_EQUAL_UINT64(11075152, s.swapOutMin);
  TEST_ASSERT_EQUAL_UINT64(1488440, s.extraLamports);
  char to[45];
  base58Encode(s.extraTo, to);
  TEST_ASSERT_EQUAL_STRING("gasTzr94Pmp4Gf8vknQnqxeYxdgwFjbgdJa4msYRpnB", to);
  TEST_ASSERT_TRUE(s.feePaidByOther);
  base58Encode(s.from, to);
  TEST_ASSERT_EQUAL_STRING("G2aEGJFQYQUQPMmUT7RAnqFBX3hvHjENQ1GcUQDZ8EPB", to);
}

static void test_jupiter_exact_out_swap() {
  // The same transaction with the exact-out instruction name: then the first amount is what
  // you get and the second what Jupiter expects to take from you.
  Bytes m = fromHex(kJupiterWalletSwap);
  const uint8_t exactOut[8] = {0x35, 0x60, 0xe5, 0xca, 0xd8, 0xbb, 0xfa, 0x18};
  size_t at = 0;
  for (size_t i = 0; i + 8 <= m.size(); i++) {
    if (m[i] == 0xd1 && m[i + 1] == 0x98 && m[i + 2] == 0x53 && m[i + 3] == 0x93) at = i;
  }
  TEST_ASSERT_TRUE(at > 0);
  memcpy(&m[at], exactOut, 8);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSwap, s.kind);
  TEST_ASSERT_TRUE(s.exactOut);
  TEST_ASSERT_EQUAL_UINT64(11433690, s.swapInQuoted);
  // at most: + 3% slippage (rounded up) = 11776701, + 0.14% fee (rounded up) = 11793189
  TEST_ASSERT_EQUAL_UINT64(11793189, s.swapInAmount);
  TEST_ASSERT_EQUAL_UINT64(3412310, s.swapOutQuoted);
  TEST_ASSERT_EQUAL_UINT64(3407532, s.swapOutMin);  // minus the 0.14% fee, rounded down
  char buf[48];
  txAmountText(s, buf, sizeof buf);
  TEST_ASSERT_EQUAL_STRING("up to 11.793189 JUP", buf);
}

static void test_tampered_jupiter_swaps_stay_unknown() {
  // The destination account is no longer your SOL account: we can't say what you get.
  Bytes m = fromHex(kJupiterWalletSwap);
  m[5 + 9 * 32] ^= 1;  // key 9 = your wrapped-SOL account
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
  TEST_ASSERT_EQUAL_STRING("Jupiter", s.swapEngine);
  TEST_ASSERT_EQUAL_UINT64(0, s.extraLamports);

  // Closing your SOL account into someone else's wallet: unknown.
  m = fromHex(kJupiterWalletSwap);
  TEST_ASSERT_EQUAL_HEX8(0x01, m[722]);
  m[722] = 0;  // the "send what's left to" account -> key 0 (the gas payer)
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
}

static void test_format_units() {
  char out[24];
  formatUnits(12500000, 6, out);
  TEST_ASSERT_EQUAL_STRING("12.5", out);
  formatUnits(7, 0, out);
  TEST_ASSERT_EQUAL_STRING("7", out);
  formatUnits(1, 9, out);
  TEST_ASSERT_EQUAL_STRING("0.000000001", out);
  formatUnits(100000, 5, out);  // BONK has 5 decimals
  TEST_ASSERT_EQUAL_STRING("1", out);
}

static void test_amount_text_for_unknown_token_shows_mint() {
  TxSummary s = {};
  s.valid = true;
  s.kind = TxSummary::kTokenTransfer;
  s.tokenAmount = 3;
  memset(s.mint, 0x44, 32);
  char text[48], mint[45];
  txAmountText(s, text, sizeof text);
  base58Encode(s.mint, mint);
  char expected[48];
  snprintf(expected, sizeof expected, "3 %.4s...%s", mint, mint + strlen(mint) - 4);
  TEST_ASSERT_EQUAL_STRING(expected, text);
}

static void test_listed_token_names() {
  static ListedToken list[kMaxListed];
  int n = 0;
  TxSummary s = {};
  s.valid = true;
  s.kind = TxSummary::kTokenTransfer;
  s.tokenAmount = 3;
  memset(s.mint, 0x44, 32);
  char mint[45];
  base58Encode(s.mint, mint);
  n = listedTokenAdd(list, n, kMaxListed, mint, "WEN", 5);
  TEST_ASSERT_EQUAL(1, n);
  // Refused: a name of Sigly's own on another mint, odd letters, a repeat, too long.
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "So11111111111111111111111111111111111111113", "usdc", 6));
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "So11111111111111111111111111111111111111113", "US DC", 6));
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "So11111111111111111111111111111111111111113", "W\xD0\x95N", 6));
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "So11111111111111111111111111111111111111113", "wen", 6));
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "So11111111111111111111111111111111111111113", "ELEVENCHARS", 6));
  TEST_ASSERT_EQUAL(1, listedTokenAdd(list, n, kMaxListed, "JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN", "JUPX", 6));

  char sym[24];
  bool listed = true;
  TEST_ASSERT_FALSE(txTokenSymbol(s, sym, sizeof sym, &listed));  // list not loaded yet
  TEST_ASSERT_FALSE(listed);
  knownTokensSetListed(list, n);
  TEST_ASSERT_TRUE(txTokenSymbol(s, sym, sizeof sym, &listed));
  TEST_ASSERT_EQUAL_STRING("WEN", sym);
  TEST_ASSERT_TRUE(listed);
  memcpy(s.mint, kUsdcMint, 32);  // one of Sigly's own: not "listed"
  TEST_ASSERT_TRUE(txTokenSymbol(s, sym, sizeof sym, &listed));
  TEST_ASSERT_FALSE(listed);
  knownTokensSetListed(nullptr, 0);
}

void setUp() {}
void tearDown() {}

static void test_sol_transfer() {
  Bytes m = phantomTransfer(false, false);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSolTransfer, s.kind);
  TEST_ASSERT_EQUAL_UINT64(10000000, s.lamports);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kPayer, s.from, 32);
  TEST_ASSERT_EQUAL_HEX8(0x11, s.to[0]);
  TEST_ASSERT_EQUAL_UINT64(80000, s.feeLamports);  // 5000 + 150,000,000 x 500 / 1,000,000
  TEST_ASSERT_FALSE(s.versioned);
}

static void test_versioned_sol_transfer() {
  Bytes m = phantomTransfer(true, false);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kSolTransfer, s.kind);
  TEST_ASSERT_TRUE(s.versioned);
}

static void test_extra_instruction_is_unknown() {
  Bytes m = phantomTransfer(false, true);
  TxSummary s;
  TEST_ASSERT_TRUE(decodeTransaction(m.data(), m.size(), &s));
  TEST_ASSERT_EQUAL(TxSummary::kUnknown, s.kind);
  TEST_ASSERT_EQUAL_UINT(2, s.programCount);
  TEST_ASSERT_EQUAL_STRING("System Program", knownProgramName(s.programs[0]));
  TEST_ASSERT_EQUAL_STRING("Token Program", knownProgramName(s.programs[1]));
}

static void test_cut_off_message_is_invalid() {
  Bytes m = phantomTransfer(false, false);
  TxSummary s;
  for (size_t cut = 0; cut < m.size(); cut++) {  // every shorter length must be refused
    TEST_ASSERT_FALSE(decodeTransaction(m.data(), cut, &s));
  }
}

static void test_base58() {
  char text[45];
  base58Encode(kPayer, text);
  TEST_ASSERT_EQUAL_STRING("HAgk14JpMQLgt6rVgv7cBQFJWFto5Dqxi472uT3DKpqk", text);
  uint8_t zeros[32] = {0};
  base58Encode(zeros, text);
  TEST_ASSERT_EQUAL_STRING("11111111111111111111111111111111", text);
  base58Encode(kComputeBudget, text);
  TEST_ASSERT_EQUAL_STRING("ComputeBudget111111111111111111111111111111", text);
}

static void test_base58_signature_length() {
  uint8_t zeros[64] = {0};
  char out[90];
  base58EncodeBytes(zeros, 64, out, sizeof out);
  TEST_ASSERT_EQUAL(64, strlen(out));  // each leading zero byte is one '1'
  uint8_t ff[64];
  memset(ff, 0xFF, sizeof ff);
  base58EncodeBytes(ff, 64, out, sizeof out);
  TEST_ASSERT_EQUAL(88, strlen(out));  // the longest a signature can get
}

static void test_more_program_names() {
  // The 32-byte constants must turn back into the well-known base58 ids.
  struct { const char* b58; const char* name; } cases[] = {
      {"JUP6LkbZbjS1jKKwapdHNy74zcZ3tLUZoi5QNyVTaV4", "Jupiter Aggregator"},
      {"TokenzQdBNbLqP5VEhdkAS6EPFLC1PHnBqCXEpPxuEb", "Token-2022"},
      {"ATokenGPvbdGVxr1b2hvZbsiqW5xWH25efTNsLJA8knL", "Associated Token"},
      {"MemoSq4gqABAXKb96qnH8TysNcWxMyWCqXgDLGmfcHr", "Memo"},
  };
  for (auto& c : cases) {
    // Decode the base58 id here (test-only, the firmware never needs to decode).
    uint8_t key[32] = {0};
    static const char* A = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
    for (const char* p = c.b58; *p; p++) {
      int carry = (int)(strchr(A, *p) - A);
      for (int i = 31; i >= 0; i--) {
        carry += key[i] * 58;
        key[i] = carry & 0xFF;
        carry >>= 8;
      }
    }
    const char* name = knownProgramName(key);
    bool found = name != nullptr && strcmp(name, c.name) == 0;
    TEST_ASSERT_TRUE_MESSAGE(found, c.name);
    char back[45];
    base58Encode(key, back);
    TEST_ASSERT_EQUAL_STRING(c.b58, back);
  }
}

static void test_plain_transfer_has_no_risks() {
  Bytes m = phantomTransfer(false, false);
  TEST_ASSERT_EQUAL_HEX8(0, risksOf(m));
}

static void test_token_approve_is_flagged() {
  Bytes approve = {4};
  addLe(approve, 1000, 8);
  TEST_ASSERT_EQUAL_HEX8(kRiskApprove, risksOf(singleInstruction(kTokenProgram, approve)));
  Bytes checked = {13};
  addLe(checked, 1000, 8);
  checked.push_back(6);  // decimals
  TEST_ASSERT_EQUAL_HEX8(kRiskApprove, risksOf(singleInstruction(kTokenProgram, checked)));
}

static void test_token_set_authority_is_flagged() {
  Bytes data = {6, 2, 0};  // SetAuthority, AccountOwner, no new authority
  TEST_ASSERT_EQUAL_HEX8(kRiskAuthority, risksOf(singleInstruction(kTokenProgram, data)));
}

static void test_harmless_token_instruction_is_not_flagged() {
  Bytes transfer = {3};  // Transfer: not a red flag by itself (still "unknown" for now)
  addLe(transfer, 1000, 8);
  TEST_ASSERT_EQUAL_HEX8(0, risksOf(singleInstruction(kTokenProgram, transfer)));
}

static void test_system_assign_and_nonce_are_flagged() {
  uint8_t system[32] = {0};
  Bytes assign;
  addLe(assign, 1, 4);
  for (int i = 0; i < 32; i++) assign.push_back(0x22);  // new owner program
  TEST_ASSERT_EQUAL_HEX8(kRiskAssign, risksOf(singleInstruction(system, assign)));
  Bytes nonce;
  addLe(nonce, 4, 4);
  TEST_ASSERT_EQUAL_HEX8(kRiskNonce, risksOf(singleInstruction(system, nonce)));
  Bytes authorize;
  addLe(authorize, 7, 4);
  for (int i = 0; i < 32; i++) authorize.push_back(0x33);
  TEST_ASSERT_EQUAL_HEX8(kRiskAuthority, risksOf(singleInstruction(system, authorize)));
}

static void test_high_fee_is_flagged() {
  Bytes memo = {'h', 'i'};
  uint8_t memoProgram[32];
  memset(memoProgram, 0x44, 32);
  // 500 000 units x 10 000 micro-lamports = 5000 lamports: normal.
  TEST_ASSERT_EQUAL_HEX8(0, risksOf(singleInstruction(memoProgram, memo, 10000)));
  // 500 000 units x 100 000 000 micro-lamports = 0.05 SOL: flagged.
  TEST_ASSERT_EQUAL_HEX8(kRiskHighFee, risksOf(singleInstruction(memoProgram, memo, 100000000)));
}

static void test_only_plain_transfers_skip_blind_signing() {
  TxSummary s;
  Bytes m = phantomTransfer(false, false);
  decodeTransaction(m.data(), m.size(), &s);
  TEST_ASSERT_FALSE(needsBlindSigning(s));
  m = phantomTransfer(false, true);
  decodeTransaction(m.data(), m.size(), &s);
  TEST_ASSERT_TRUE(needsBlindSigning(s));
  uint8_t junk[3] = {1, 2, 3};
  decodeTransaction(junk, sizeof junk, &s);
  TEST_ASSERT_TRUE(needsBlindSigning(s));  // not a transaction: never "safe"
}

static void test_risk_texts() {
  for (uint8_t bit = 1; bit <= kRiskHighFee; bit <<= 1) {
    TEST_ASSERT_TRUE(strlen(riskText((TxRisk)bit)) > 0);
    TEST_ASSERT_TRUE(strlen(riskText((TxRisk)bit)) <= 40);  // fits one line on the CYD
  }
}

static void test_format_sol() {
  char text[24];
  formatSol(10000000, text);
  TEST_ASSERT_EQUAL_STRING("0.01", text);
  formatSol(2000000000, text);
  TEST_ASSERT_EQUAL_STRING("2", text);
  formatSol(80000, text);
  TEST_ASSERT_EQUAL_STRING("0.00008", text);
  formatSol(1, text);
  TEST_ASSERT_EQUAL_STRING("0.000000001", text);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sol_transfer);
  RUN_TEST(test_versioned_sol_transfer);
  RUN_TEST(test_extra_instruction_is_unknown);
  RUN_TEST(test_cut_off_message_is_invalid);
  RUN_TEST(test_base58);
  RUN_TEST(test_base58_signature_length);
  RUN_TEST(test_more_program_names);
  RUN_TEST(test_format_sol);
  RUN_TEST(test_plain_transfer_has_no_risks);
  RUN_TEST(test_token_approve_is_flagged);
  RUN_TEST(test_token_set_authority_is_flagged);
  RUN_TEST(test_harmless_token_instruction_is_not_flagged);
  RUN_TEST(test_system_assign_and_nonce_are_flagged);
  RUN_TEST(test_high_fee_is_flagged);
  RUN_TEST(test_risk_texts);
  RUN_TEST(test_only_plain_transfers_skip_blind_signing);
  RUN_TEST(test_token_send_with_create_shows_wallet);
  RUN_TEST(test_token_send_alone_shows_token_account);
  RUN_TEST(test_phantom_token_send_with_owner_twice);
  RUN_TEST(test_token_send_odd_shapes_stay_unknown);
  RUN_TEST(test_dflow_swap_is_named_but_unknown);
  RUN_TEST(test_jupiter_wallet_swap_is_read);
  RUN_TEST(test_jupiter_exact_out_swap);
  RUN_TEST(test_tampered_jupiter_swaps_stay_unknown);
  RUN_TEST(test_format_units);
  RUN_TEST(test_amount_text_for_unknown_token_shows_mint);
  RUN_TEST(test_listed_token_names);
  RUN_TEST(test_send_with_note_is_still_a_send);
  RUN_TEST(test_send_without_note_has_empty_memo);
  RUN_TEST(test_note_is_cleaned_and_cut);
  RUN_TEST(test_odd_notes_stay_unknown);
  return UNITY_END();
}
