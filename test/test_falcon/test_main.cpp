// Runs on your computer, no board needed:  pio test -e native -f test_falcon
#include <string.h>
#include <unity.h>

#include "falcon_sign.h"

static uint8_t gSeed[64];
static uint8_t gPk[kFalconPublicKeySize], gSk[kFalconSecretKeySize];

void setUp() {
  for (int i = 0; i < 64; i++) gSeed[i] = (uint8_t)(i * 3 + 5);
  TEST_ASSERT_TRUE(falconKeyFromSeed(gSeed, gPk, gSk));
}
void tearDown() {}

// The recovery words must bring the Falcon key back: same seed, same key.
static void test_same_seed_same_key() {
  uint8_t pk2[kFalconPublicKeySize], sk2[kFalconSecretKeySize];
  TEST_ASSERT_TRUE(falconKeyFromSeed(gSeed, pk2, sk2));
  TEST_ASSERT_EQUAL_MEMORY(gPk, pk2, kFalconPublicKeySize);
  TEST_ASSERT_EQUAL_MEMORY(gSk, sk2, kFalconSecretKeySize);
  TEST_ASSERT_EQUAL_UINT8(0x09, gPk[0]);  // Falcon-512 public key header
}

static void test_other_seed_other_key() {
  uint8_t seed2[64], pk2[kFalconPublicKeySize], sk2[kFalconSecretKeySize];
  memcpy(seed2, gSeed, 64);
  seed2[0] ^= 1;
  TEST_ASSERT_TRUE(falconKeyFromSeed(seed2, pk2, sk2));
  TEST_ASSERT_TRUE(memcmp(gPk, pk2, kFalconPublicKeySize) != 0);
}

// A spend message like the vault's: sign it, check it, and a changed amount must fail.
static void test_sign_and_verify() {
  uint8_t msg[94] = "fortress-spend";
  msg[80] = 0x40;  // the amount
  uint8_t sig[kFalconSignatureSize];
  size_t used = 0;
  TEST_ASSERT_TRUE(falconSign(gSk, msg, sizeof msg, sig, &used));
  TEST_ASSERT_TRUE(used > 40 && used <= kFalconSignatureSize);
  TEST_ASSERT_EQUAL_UINT8(0x39, sig[0]);  // Falcon-512 signature header
  TEST_ASSERT_TRUE(falconVerify(gPk, msg, sizeof msg, sig, used));
  msg[80] = 0x41;
  TEST_ASSERT_FALSE(falconVerify(gPk, msg, sizeof msg, sig, used));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_same_seed_same_key);
  RUN_TEST(test_other_seed_other_key);
  RUN_TEST(test_sign_and_verify);
  return UNITY_END();
}
