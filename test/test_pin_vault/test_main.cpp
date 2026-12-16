// Runs on your computer, no board needed:  pio test -e native
#include <string.h>
#include <unity.h>

#include "pin_vault.h"

// Made-up seed and "random" bytes, so every run is the same. Tests only.
static uint8_t gSeed[64];
static uint8_t gRandom[kVaultRandomSize];
static uint8_t gVault[kVaultSize];

void setUp() {
  for (int i = 0; i < 64; i++) gSeed[i] = (uint8_t)(i * 7 + 1);
  for (int i = 0; i < (int)kVaultRandomSize; i++) gRandom[i] = (uint8_t)(200 - i);
  TEST_ASSERT_TRUE(vaultSeal(gSeed, "123456", gRandom, gVault));
}
void tearDown() {}

// The vault must not contain the seed in readable form.
static void test_seal_hides_the_seed() {
  TEST_ASSERT_EQUAL_UINT8(1, gVault[0]);
  TEST_ASSERT_NOT_EQUAL(0, memcmp(gVault + 59, gSeed, 64));
}

// The right PIN gives back the exact seed.
static void test_right_pin_opens() {
  uint8_t out[64];
  TEST_ASSERT_TRUE_MESSAGE(vaultOpen(gVault, "123456", out),
                           "right PIN refused");
  TEST_ASSERT_EQUAL_HEX8_ARRAY(gSeed, out, 64);
}

// A wrong PIN is refused and leaves nothing behind.
static void test_wrong_pin_refused() {
  uint8_t out[64];
  memset(out, 0xAA, sizeof out);
  TEST_ASSERT_FALSE(vaultOpen(gVault, "123457", out));
  uint8_t zeros[64] = {0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(zeros, out, 64);
}

// Flip one bit of the stored vault: the seal check catches it.
static void test_tampered_vault_refused() {
  uint8_t out[64];
  gVault[80] ^= 0x01;
  TEST_ASSERT_FALSE(vaultOpen(gVault, "123456", out));
}

// Weakening the Argon2 settings in the header is caught too (they are sealed).
static void test_weaker_settings_refused() {
  uint8_t out[64];
  gVault[2] = 1;  // passes 8 -> 1
  TEST_ASSERT_FALSE(vaultOpen(gVault, "123456", out));
}

// A vault made with today's settings needs no upgrade; one made with other settings does.
static void test_upgrade_check() {
  TEST_ASSERT_FALSE(vaultNeedsUpgrade(gVault));
  TEST_ASSERT_EQUAL_UINT(gVault[1] * 1024u, vaultWorkBytes(gVault));
  gVault[2] ^= 0x01;
  TEST_ASSERT_TRUE(vaultNeedsUpgrade(gVault));
}

static void test_pin_rules() {
  TEST_ASSERT_TRUE(pinAllowed("1234"));
  TEST_ASSERT_TRUE(pinAllowed("12345678"));
  TEST_ASSERT_TRUE(pinAllowed("12a4"));
  TEST_ASSERT_TRUE(pinAllowed("Tr0ub4dor & #3!"));
  TEST_ASSERT_TRUE(pinAllowed("abandon ability able about above absent"));
  TEST_ASSERT_FALSE(pinAllowed("123"));
  TEST_ASSERT_FALSE(pinAllowed(""));
  TEST_ASSERT_FALSE(pinAllowed("12\n34"));        // control character
  TEST_ASSERT_FALSE(pinAllowed("caf\xC3\xA9"));   // non-ASCII (e with accent)

  char longest[kPinMax + 2];
  memset(longest, 'x', kPinMax);
  longest[kPinMax] = '\0';
  TEST_ASSERT_TRUE(pinAllowed(longest));
  longest[kPinMax] = 'x';
  longest[kPinMax + 1] = '\0';
  TEST_ASSERT_FALSE(pinAllowed(longest));

  uint8_t v[kVaultSize];
  TEST_ASSERT_FALSE(vaultSeal(gSeed, "12", gRandom, v));
}

// A PIN chosen today needs 6 characters.
static void test_new_pin_needs_six() {
  TEST_ASSERT_FALSE(newPinAllowed("1234"));
  TEST_ASSERT_FALSE(newPinAllowed("12345"));
  TEST_ASSERT_TRUE(newPinAllowed("123456"));
  TEST_ASSERT_TRUE(newPinAllowed("Blue Fox #42!"));
  TEST_ASSERT_FALSE(newPinAllowed("123456\n"));  // the other rules still apply
}

// Older 4 and 5 character PINs still unlock, and can still be locked again (the board
// re-seals a vault with the same PIN when the Argon2 settings change).
static void test_short_pins_still_lock_and_open() {
  uint8_t v[kVaultSize], out[64];
  TEST_ASSERT_TRUE(pinAllowed("1234"));
  TEST_ASSERT_TRUE(vaultSeal(gSeed, "1234", gRandom, v));
  TEST_ASSERT_TRUE(vaultOpen(v, "1234", out));
  TEST_ASSERT_TRUE(vaultSeal(gSeed, "12345", gRandom, v));
  TEST_ASSERT_TRUE(vaultOpen(v, "12345", out));
}

// A vault locked with PIN "1234" by the firmware from before letters were allowed (bytes
// copied from that version). It must keep opening: this is every Sigly already in a drawer.
static const uint8_t kOldDigitVault[kVaultSize] = {
    0x01, 0x40, 0xC8, 0xC8, 0xC7, 0xC6, 0xC5, 0xC4, 0xC3, 0xC2, 0xC1, 0xC0,
    0xBF, 0xBE, 0xBD, 0xBC, 0xBB, 0xBA, 0xB9, 0xB8, 0xB7, 0xB6, 0xB5, 0xB4,
    0xB3, 0xB2, 0xB1, 0xB0, 0xAF, 0xAE, 0xAD, 0xAC, 0xAB, 0xAA, 0xA9, 0xA8,
    0xA7, 0xA6, 0xA5, 0xA4, 0xA3, 0xA2, 0xA1, 0xB4, 0x3E, 0x34, 0x02, 0x88,
    0x8B, 0x69, 0x29, 0x6A, 0xF0, 0xE1, 0x92, 0x3F, 0xC3, 0x47, 0x4D, 0x89,
    0x07, 0xF8, 0x92, 0xC4, 0x77, 0x8E, 0xD5, 0x39, 0xF2, 0xC3, 0x30, 0xB0,
    0x45, 0x9C, 0xC8, 0x5F, 0xE6, 0xE6, 0x73, 0x18, 0xE7, 0x38, 0xCC, 0x8A,
    0xAF, 0x14, 0xA1, 0x59, 0x30, 0x5E, 0x4A, 0xB8, 0xD3, 0x8C, 0x37, 0xE2,
    0x85, 0xEE, 0x36, 0xBB, 0xE8, 0x63, 0xAF, 0xEA, 0xB2, 0xED, 0x27, 0x8F,
    0x8F, 0x11, 0x07, 0x1B, 0x31, 0x59, 0xB9, 0x53, 0xF3, 0x33, 0xEF, 0x21,
    0xB7, 0xAD, 0xD0};

static void test_old_digit_vault_still_opens() {
  uint8_t out[64];
  TEST_ASSERT_TRUE_MESSAGE(vaultOpen(kOldDigitVault, "1234", out), "old 4-digit vault refused");
  TEST_ASSERT_EQUAL_HEX8_ARRAY(gSeed, out, 64);
  TEST_ASSERT_FALSE(vaultOpen(kOldDigitVault, "1235", out));
}

// Letters and symbols lock and unlock like digits, and case matters.
static void test_passphrase_round_trip() {
  const char* phrase = "Blue Fox #42!";
  uint8_t v[kVaultSize], out[64];
  TEST_ASSERT_TRUE(vaultSeal(gSeed, phrase, gRandom, v));
  TEST_ASSERT_TRUE(vaultOpen(v, phrase, out));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(gSeed, out, 64);
  TEST_ASSERT_FALSE(vaultOpen(v, "blue fox #42!", out));
}

// Three slots: the old vault as slot 0, a second wallet in slot 1, a decoy in slot 2.
static void test_slots_open_only_their_own() {
  uint8_t slots[kSlots][kVaultSize];
  memcpy(slots[0], kOldDigitVault, kVaultSize);
  uint8_t seed2[64];
  for (int i = 0; i < 64; i++) seed2[i] = (uint8_t)(255 - i);
  TEST_ASSERT_TRUE(vaultSeal(seed2, "hidden wallet", gRandom, slots[1]));
  uint8_t noise[kVaultSize - 3];
  for (int i = 0; i < (int)sizeof noise; i++) noise[i] = (uint8_t)(i * 31 + 7);
  vaultDecoy(noise, slots[2]);

  uint8_t out[64];
  TEST_ASSERT_EQUAL_INT(0, vaultOpenAny(slots, kSlots, "1234", out));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(gSeed, out, 64);
  TEST_ASSERT_EQUAL_INT(1, vaultOpenAny(slots, kSlots, "hidden wallet", out));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(seed2, out, 64);
  TEST_ASSERT_EQUAL_INT(-1, vaultOpenAny(slots, kSlots, "4321", out));
  uint8_t zeros[64] = {0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(zeros, out, 64);
}

// A decoy looks like a vault from outside: same header, never needs an upgrade.
static void test_decoy_looks_like_a_vault() {
  uint8_t noise[kVaultSize - 3] = {1, 2, 3};
  uint8_t d[kVaultSize];
  vaultDecoy(noise, d);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(gVault, d, 3);
  TEST_ASSERT_FALSE(vaultNeedsUpgrade(d));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_seal_hides_the_seed);
  RUN_TEST(test_right_pin_opens);
  RUN_TEST(test_wrong_pin_refused);
  RUN_TEST(test_tampered_vault_refused);
  RUN_TEST(test_weaker_settings_refused);
  RUN_TEST(test_upgrade_check);
  RUN_TEST(test_pin_rules);
  RUN_TEST(test_new_pin_needs_six);
  RUN_TEST(test_short_pins_still_lock_and_open);
  RUN_TEST(test_old_digit_vault_still_opens);
  RUN_TEST(test_passphrase_round_trip);
  RUN_TEST(test_slots_open_only_their_own);
  RUN_TEST(test_decoy_looks_like_a_vault);
  return UNITY_END();
}
