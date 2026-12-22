// Runs on your computer, no board needed:  pio test -e native -f test_mldsa
// The post-quantum (ML-DSA-44, SIMD-0759) key, address, v2 decoder and E0 42/43 commands.
// Expected values come from outside this code: Python (BIP39 + SLIP-10, the curve test) and
// the Rust reference (blueshift-gg/solana-sdk rev 68650ae, MlDsa44Keypair::from_seed).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "apdu.h"
#include "curve_check.h"
#include "keys.h"
#include "mldsa_sign.h"
#include "sha256.h"
#include "tx_decode.h"
#include "tx_v2.h"

// BIP39 seed of the PUBLIC test phrase "abandon abandon ... about" (no passphrase). Tests only.
static const uint8_t kTestSeed[64] = {
    0x5e, 0xb0, 0x0b, 0xbd, 0xdc, 0xf0, 0x69, 0x08, 0x48, 0x89, 0xa8, 0xab, 0x91, 0x55, 0x56, 0x81,
    0x65, 0xf5, 0xc4, 0x53, 0xcc, 0xb8, 0x5e, 0x70, 0x81, 0x1a, 0xae, 0xd6, 0xf6, 0xda, 0x5f, 0xc1,
    0x9a, 0x5a, 0xc4, 0x0b, 0x38, 0x9c, 0xd3, 0x70, 0xd0, 0x86, 0x20, 0x6d, 0xec, 0x8a, 0xa6, 0xc4,
    0x3d, 0xae, 0xa6, 0x69, 0x0f, 0x20, 0xad, 0x3d, 0x8d, 0x48, 0xb2, 0xd2, 0xce, 0x9e, 0x38, 0xe4};

// The test vector (also in docs/post-quantum.md):
//   seed32  = SLIP-10 m/44'/501'/0'/0'/759'
//   xi      = sha256("solana-ml-dsa-44-key-derive-v1" || seed32)
//   sha256(public key), address (base58 9p5aCeWu5kbPpKeK5rzMgMc7ysYNA56QgK7f9pce1EVm), bump 254
static const char kSeed32[] = "0f95ede8d2c996ba6a9568435e0d2798b15038c91c7bcdaf2661bec9dbbe25f4";
static const char kXi[] = "9c6594b526ba21b63a7c9c0438c0ce6bb43ef299edce00bceea4e0a2597aa42d";
static const char kPkHash[] = "7a976d1036111b79a0ccb75ad385e33ed5b6e7ea8627a58a8c2929a635e9af74";
static const char kAddress[] = "82ecf6a7cb63fe3fde1a8d8bdafc108df85a496cfb3c379829940a8f3e0cd548";
static const uint8_t kBump = 254;

// An unsigned v2 message built by the Rust reference (pq_send unsigned): 0.001 SOL from the
// address above to 4EFQxFhw...7RNg, CU limit 10,000, loaded data limit 64 KB, zero blockhash.
static const char kMsg[] =
    "820100010c000000000000000000000000000000000000000000000000000000000000000000000001038"
    "2ecf6a7cb63fe3fde1a8d8bdafc108df85a496cfb3c379829940a8f3e0cd5482ff7e8795ab38f81ab5a33"
    "026b3ee6723dca660eccb51bf553aae9ede369bab9000000000000000000000000000000000000000000"
    "0000000000000000000000102700000000010002020c0000010200000040420f0000000000";

static const size_t kMsgPayerOffset = 42;  // account 0, the fee payer, in kMsg

// The registry recipe on the same test phrase (also in docs/post-quantum.md):
//   wallet = SLIP-10 m/44'/501'/0'/0' (the main account; address HAgk14Jp...)
//   xi     = HKDF-SHA256(salt = tag(".../master"), wallet, info = tag(".../keygen") || 01 01)
// kRegAddress and kRegBump: Python, from the Rust public key (the curve test as above).
// kRegXi and kRegPkHash come from the registry's Rust code (c9fedb9) run on kRegWallet.
static const char kRegWallet[] = "37df573b3ac4ad5b522e064e25b63ea16bcbe79d449e81a0268d1047948bb445";
static const char kRegXi[] = "83dafc82a3a092092140c37bfec9c33c76c51a7107335ef25a25753eb87e880c";
static const char kRegPkHash[] = "f3a83cc9abc7795d49bafc3b31059142369eaa5b52f57abd379d4c7b99d0cf98";
static const char kRegAddress[] = "f09a4fa77b35e07abd8aca4c2e2720c61a527c4a684c7018750af9fc94193632";
static const uint8_t kRegBump = 255;
// The registry's own test: WalletSeed::new([7; 32]).keygen_seed(MlDsa44)
static const char kRegXiSeven[] = "08b6f1f28d374e1fe3a181dd5f7cb8bae246d21990ed2b8adf80754a6dddc68f";

static size_t fromHex(const char* hex, uint8_t* out) {
  size_t n = strlen(hex) / 2;
  for (size_t i = 0; i < n; i++) {
    unsigned v;
    sscanf(hex + 2 * i, "%2x", &v);
    out[i] = (uint8_t)v;
  }
  return n;
}

static bool gYes = true;
static bool approve(const uint8_t*, size_t) { return gYes; }

void setUp() {
  setSeed(kTestSeed);
  setMlDsaRecipe(MlDsaRecipe::kSigly);  // the default; the registry tests switch it
  gYes = true;
  setPqApprovalCallback(approve);
}
void tearDown() {}

static void test_curve_check_matches_python() {
  // Random points, sorted by Python's on_curve() (the one pq_c3_demo.py used on edgenet).
  const char* on[] = {"8ffed6122b99f51e539d09f867ae34d5760bcfa3aade2e3c3fbf533b22407e51",
                      "f9b054d2c92bf046f110d82217f2f8a25ab83e917cbbd19fec802d1931286cce",
                      "14b209521f4c29811468d16c99db10017cef700c1dec86655ec2255385029193",
                      "cd6c8ebe4aa0bd11afd849d0b8744deca628bc655c45f9282bd27ab7af09242d",
                      "b4ce4d922f2c6753a1791075bd79c208f75f574b0b05776866db684bdc43dce3",
                      "9c1dfaa10d40d1a0da063156034cbbb4ae959008bafc0510a96306bdc05b8578",
                      // the Ed25519 base point
                      "5866666666666666666666666666666666666666666666666666666666666666"};
  const char* off[] = {"0ffa8913ebee50c8c63372cc1d7881fd94f406e402b6925f17062c007a8fda25",
                       "2f6165f099e30f2184e062dfcd0f2c3e4aeb02ca2f18ddcb60430c84ac761406",
                       "37ff70a04162c93697d6c4c66698ccfa2558a558277106eb238899c54f28028f",
                       "35b0e3e4679aa0647524bc3d44a556f243d638ba678376cb54736ad8884f40d5",
                       "8bda091efc08719e6c18fb8cf79b28abfb7cc8f2074f6d3b585f50ed87cf4967",
                       "869ad7c19fa08f7997dc094379323b5f1dd0683bb2305cfc4948c2ed9dd77425",
                       kAddress};  // a typed-signer address must be off the curve
  uint8_t p[32];
  for (const char* h : on) {
    fromHex(h, p);
    TEST_ASSERT_TRUE_MESSAGE(onEd25519Curve(p), h);
  }
  for (const char* h : off) {
    fromHex(h, p);
    TEST_ASSERT_FALSE_MESSAGE(onEd25519Curve(p), h);
  }
}

static void test_vector_seed_xi_key_address() {
  uint8_t seed32[32], want[32], xi[32];
  TEST_ASSERT_TRUE(mldsaWalletSeed(seed32));
  fromHex(kSeed32, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, seed32, 32);
  mldsaXi(seed32, xi);
  fromHex(kXi, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, xi, 32);

  uint8_t* pk = (uint8_t*)malloc(kMlDsaPublicKeySize);
  uint8_t* sk = (uint8_t*)malloc(kMlDsaSecretKeySize);
  TEST_ASSERT_TRUE(mldsaKeyPair(seed32, pk, sk));
  uint8_t hash[32];
  Sha256 h;
  sha256Init(&h);
  sha256Update(&h, pk, kMlDsaPublicKeySize);
  sha256Final(&h, hash);
  fromHex(kPkHash, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, hash, 32);  // same key as the Rust reference

  uint8_t addr[32], bump = 0;
  TEST_ASSERT_TRUE(typedSignerAddress(pk, addr, &bump));
  fromHex(kAddress, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, addr, 32);
  TEST_ASSERT_EQUAL_UINT8(kBump, bump);
  free(pk);
  free(sk);
}

static size_t sendSign(const uint8_t* msg, size_t len, size_t part, uint8_t* out, size_t cap);

// ---- The registry recipe (pq-key-registry, clients/keys/src/derive.rs at c9fedb9) ----

// HMAC-SHA256 itself: RFC 5869 test case 1 (HKDF-SHA256, L = 42; the first 32 bytes are T(1)).
static void test_hmac_sha256_rfc5869_case1() {
  uint8_t ikm[22], salt[13], info[10 + 1], prk[32], t1[32], want[32];
  memset(ikm, 0x0b, sizeof ikm);
  for (int i = 0; i < 13; i++) salt[i] = (uint8_t)i;
  for (int i = 0; i < 10; i++) info[i] = (uint8_t)(0xf0 + i);
  info[10] = 0x01;
  hmacSha256(salt, sizeof salt, ikm, sizeof ikm, prk);
  fromHex("077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5", want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, prk, 32);
  hmacSha256(prk, sizeof prk, info, sizeof info, t1);
  fromHex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf", want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, t1, 32);
}

// The registry's own pinned vector: WalletSeed::new([7; 32]).keygen_seed(MlDsa44).
static void test_registry_xi_matches_their_vector() {
  uint8_t wallet[32], xi[32], want[32];
  memset(wallet, 7, sizeof wallet);
  mldsaRegistryXi(wallet, xi);
  fromHex(kRegXiSeven, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, xi, 32);
}

// The test phrase through the registry recipe, checked against their Rust code
// (WalletSeed::new(main account seed) -> keygen_seed -> RustCryptoBackend::keypair_from_seed).
static void test_registry_vector_seed_xi_key_address() {
  uint8_t wallet[32], want[32], xi[32];
  TEST_ASSERT_TRUE(mldsaWalletSeed(wallet, MlDsaRecipe::kRegistry));
  fromHex(kRegWallet, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, wallet, 32);  // the main account at m/44'/501'/0'/0'
  mldsaRegistryXi(wallet, xi);
  fromHex(kRegXi, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, xi, 32);

  uint8_t* pk = (uint8_t*)malloc(kMlDsaPublicKeySize);
  uint8_t* sk = (uint8_t*)malloc(kMlDsaSecretKeySize);
  TEST_ASSERT_TRUE(mldsaKeyPair(wallet, pk, sk, MlDsaRecipe::kRegistry));
  uint8_t hash[32];
  Sha256 h;
  sha256Init(&h);
  sha256Update(&h, pk, kMlDsaPublicKeySize);
  sha256Final(&h, hash);
  fromHex(kRegPkHash, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, hash, 32);  // same key as the registry's Rust code

  uint8_t addr[32], bump = 0;
  TEST_ASSERT_TRUE(typedSignerAddress(pk, addr, &bump));
  fromHex(kRegAddress, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, addr, 32);
  TEST_ASSERT_EQUAL_UINT8(kRegBump, bump);
  free(pk);
  free(sk);
}

// The setting reaches E0 42 and E0 43: registry address out, and a signature that verifies
// under the registry key with that address as context.
static void test_apdu_follows_the_recipe() {
  setMlDsaRecipe(MlDsaRecipe::kRegistry);
  const uint8_t cmd[] = {0xe0, 0x42, 0x00, 0x00, 0x00};
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = handleApdu(cmd, sizeof cmd, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(kMlDsaPublicKeySize + 1 + 32 + 2, n);
  TEST_ASSERT_EQUAL_UINT8(kRegBump, out[kMlDsaPublicKeySize]);
  uint8_t want[32];
  fromHex(kRegAddress, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, out + kMlDsaPublicKeySize + 1, 32);

  // The Sigly-address message is refused now: its fee payer is not this key's address.
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  n = sendSign(msg, len, 200, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_NOT_EQUAL(0x90, out[0]);

  // The same message paid by the registry address signs, and verifies.
  memcpy(msg + kMsgPayerOffset, want, 32);
  n = sendSign(msg, len, 200, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(kTypedSignatureSize + 2, n);
  TEST_ASSERT_EQUAL_HEX8(0x90, out[n - 2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out[0]);
  TEST_ASSERT_TRUE(mldsaVerifyWithContext(out + 2, msg, len, want,
                                          out + 2 + kMlDsaPublicKeySize));
}

static void test_locked_wallet_has_no_key() {
  clearSeed();
  uint8_t seed32[32];
  TEST_ASSERT_FALSE(mldsaWalletSeed(seed32));
  const uint8_t cmd[] = {0xe0, 0x42, 0x00, 0x00, 0x00};
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = handleApdu(cmd, sizeof cmd, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX8(0x69, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x85, out[1]);
}

static void test_decode_v2_transfer() {
  uint8_t msg[256], want[32];
  size_t len = fromHex(kMsg, msg);
  V2Summary v;
  TEST_ASSERT_TRUE(decodeV2Message(msg, len, &v));
  TEST_ASSERT_TRUE(v.valid);
  TEST_ASSERT_TRUE(v.isTransfer);
  TEST_ASSERT_EQUAL_UINT64(1000000, v.lamports);
  TEST_ASSERT_TRUE(v.hasComputeLimit);
  TEST_ASSERT_EQUAL_UINT32(10000, v.computeLimit);
  TEST_ASSERT_FALSE(v.hasPriorityFee);
  fromHex(kAddress, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, v.feePayer, 32);
  TEST_ASSERT_EQUAL_HEX8(0x2f, v.to[0]);  // 4EFQxFhw...
}

static void test_decode_v2_rejects_broken() {
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  V2Summary v;
  TEST_ASSERT_FALSE(decodeV2Message(msg, len - 1, &v));  // cut short
  msg[len] = 0;
  TEST_ASSERT_FALSE(decodeV2Message(msg, len + 1, &v));  // a byte hidden at the end
  msg[0] = 0x81;
  TEST_ASSERT_FALSE(decodeV2Message(msg, len, &v));  // v1, not v2
  msg[0] = 0x82;
  msg[4] |= 0x20;
  TEST_ASSERT_FALSE(decodeV2Message(msg, len, &v));  // unknown config bit
  msg[4] &= ~0x20;
  // Not a transfer (instruction 3 instead of 2): still valid, but not shown as a send.
  msg[len - 12] = 3;
  TEST_ASSERT_TRUE(decodeV2Message(msg, len, &v));
  TEST_ASSERT_TRUE(v.valid);
  TEST_ASSERT_FALSE(v.isTransfer);
}

// E0 42: public key | bump | address, the same as the Rust reference.
static void test_apdu_public_key() {
  const uint8_t cmd[] = {0xe0, 0x42, 0x00, 0x00, 0x00};
  static uint8_t out[kTypedSignatureSize + 2];
  TEST_ASSERT_EQUAL_UINT(kTypedSignatureSize + 2, apduResponseCapacity(cmd, sizeof cmd));
  size_t n = handleApdu(cmd, sizeof cmd, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(kMlDsaPublicKeySize + 1 + 32 + 2, n);
  TEST_ASSERT_EQUAL_HEX8(0x90, out[n - 2]);
  TEST_ASSERT_EQUAL_UINT8(kBump, out[kMlDsaPublicKeySize]);
  uint8_t want[32];
  fromHex(kAddress, want);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, out + kMlDsaPublicKeySize + 1, 32);
}

// Sends `msg` in parts of `part` bytes, like a wallet would. Returns the last answer's length.
static size_t sendSign(const uint8_t* msg, size_t len, size_t part, uint8_t* out, size_t cap) {
  size_t at = 0, n = 0;
  do {
    size_t take = len - at < part ? len - at : part;
    uint8_t cmd[5 + 255];
    cmd[0] = 0xe0;
    cmd[1] = 0x43;
    cmd[2] = 0;
    cmd[3] = (uint8_t)((at ? 0x01 : 0) | (at + take < len ? 0x02 : 0));
    cmd[4] = (uint8_t)take;
    memcpy(cmd + 5, msg + at, take);
    n = handleApdu(cmd, 5 + take, out, cap);
    at += take;
    if (at < len) {
      TEST_ASSERT_EQUAL_UINT(2, n);
      TEST_ASSERT_EQUAL_HEX8(0x90, out[0]);
    }
  } while (at < len);
  return n;
}

// E0 43: an approved transfer -> a typed signature the public key accepts, with the
// address as context (what edgenet checks).
static void test_apdu_sign_verifies() {
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = sendSign(msg, len, 60, out, sizeof out);  // three parts
  TEST_ASSERT_EQUAL_UINT(kTypedSignatureSize + 2, n);
  TEST_ASSERT_EQUAL_HEX8(0x90, out[n - 2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out[0]);  // scheme ML-DSA-44
  TEST_ASSERT_EQUAL_UINT8(kBump, out[1]);
  uint8_t addr[32];
  fromHex(kAddress, addr);
  const uint8_t* pk = out + 2;
  const uint8_t* sig = out + 2 + kMlDsaPublicKeySize;
  TEST_ASSERT_TRUE(mldsaVerifyWithContext(pk, msg, len, addr, sig));
  uint8_t empty[32] = {0};
  TEST_ASSERT_FALSE(mldsaVerifyWithContext(pk, msg, len, empty, sig));  // context matters
  msg[50] ^= 1;
  TEST_ASSERT_FALSE(mldsaVerifyWithContext(pk, msg, len, addr, sig));
}

static void test_apdu_sign_refused() {
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  static uint8_t out[kTypedSignatureSize + 2];
  gYes = false;
  size_t n = sendSign(msg, len, 255, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX8(0x69, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x85, out[1]);
}

// A message that pays from someone else's address is never even shown.
static void test_apdu_sign_wrong_payer() {
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  msg[42] ^= 0xff;  // account 0 is no longer our address
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = sendSign(msg, len, 255, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX8(0x6a, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x80, out[1]);
}

// A valid v2 message that is not a plain transfer is refused before any screen: no blind
// signing for the post-quantum key, even with the "Unknown transactions" switch on.
static void test_apdu_sign_refuses_non_transfer() {
  uint8_t msg[256];
  size_t len = fromHex(kMsg, msg);
  msg[len - 12] = 3;  // System instruction 3 instead of 2 (transfer)
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = sendSign(msg, len, 255, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX8(0x6a, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x80, out[1]);
}

// The dummy message scripts/pq_ble.py ed25519-test sends must read as a plain SOL transfer,
// or the screen would offer only Reject and the re-test could not pass.
static void test_driver_ed25519_dummy_is_readable() {
  static const char kLegacy[] =
      "010001038d65fcf7d4880cd5224b36c33e43617cc519fc6514f79759f65fb571649dffab9ed9517d503dbc"
      "afdfe7dc9252bef82e4079bdec935484ea9c011218aeeb386f000000000000000000000000000000000000"
      "00000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
      "00000001020200010c020000000100000000000000";
  uint8_t m[256];
  size_t len = fromHex(kLegacy, m);
  TxSummary tx;
  decodeTransaction(m, len, &tx);
  TEST_ASSERT_TRUE(tx.valid);
  TEST_ASSERT_EQUAL_INT(TxSummary::kSolTransfer, tx.kind);
  TEST_ASSERT_EQUAL_UINT64(1, tx.lamports);
}

static void test_apdu_extend_without_start() {
  const uint8_t cmd[] = {0xe0, 0x43, 0x00, 0x01, 0x01, 0x82};
  static uint8_t out[kTypedSignatureSize + 2];
  size_t n = handleApdu(cmd, sizeof cmd, out, sizeof out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX8(0x6a, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x80, out[1]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_curve_check_matches_python);
  RUN_TEST(test_vector_seed_xi_key_address);
  RUN_TEST(test_hmac_sha256_rfc5869_case1);
  RUN_TEST(test_registry_xi_matches_their_vector);
  RUN_TEST(test_registry_vector_seed_xi_key_address);
  RUN_TEST(test_apdu_follows_the_recipe);
  RUN_TEST(test_locked_wallet_has_no_key);
  RUN_TEST(test_decode_v2_transfer);
  RUN_TEST(test_decode_v2_rejects_broken);
  RUN_TEST(test_apdu_public_key);
  RUN_TEST(test_apdu_sign_verifies);
  RUN_TEST(test_apdu_sign_refused);
  RUN_TEST(test_apdu_sign_wrong_payer);
  RUN_TEST(test_apdu_sign_refuses_non_transfer);
  RUN_TEST(test_driver_ed25519_dummy_is_readable);
  RUN_TEST(test_apdu_extend_without_start);
  return UNITY_END();
}
