// Runs on your computer, no board needed:  pio test -e native
#include <string.h>
#include <unity.h>

#include "signer_store.h"

// Flash made of RAM: 2 sectors, erased = 0xFF. Can be told to fail after N writes (power cut).
struct FakeFlash : FlashIO {
  uint8_t mem[2 * kStoreSector];
  int writesLeft = 1000000;
  FakeFlash() { memset(mem, 0xFF, sizeof mem); }
  bool read(size_t o, uint8_t* out, size_t n) override { memcpy(out, mem + o, n); return true; }
  bool eraseSector(int s) override { memset(mem + s * kStoreSector, 0xFF, kStoreSector); return true; }
  bool write(size_t o, const uint8_t* in, size_t n) override {
    if (writesLeft-- <= 0) return false;
    memcpy(mem + o, in, n);
    return true;
  }
};

static FakeFlash* gF;
void setUp() { gF = new FakeFlash(); }
void tearDown() { delete gF; }

static void fill(uint8_t* v, uint8_t base) { for (size_t i = 0; i < kStoreVaultLen; i++) v[i] = (uint8_t)(base + i); }

static void test_blank_flash_is_an_empty_store() {
  SignerStore s(gF);
  TEST_ASSERT_TRUE(s.begin("signer", false));
  TEST_ASSERT_EQUAL(0, s.getBytesLength("vault"));
  TEST_ASSERT_EQUAL(0, s.getUChar("fails", 0));
  TEST_ASSERT_FALSE(s.isKey("seed"));
}

static void test_values_survive_a_restart() {
  uint8_t v[kStoreVaultLen], back[kStoreVaultLen];
  fill(v, 9);
  { SignerStore s(gF); s.begin("signer", false);
    TEST_ASSERT_EQUAL(kStoreVaultLen, s.putBytes("vault2", v, sizeof v));
    TEST_ASSERT_EQUAL(1, s.putUChar("fails", 2)); s.end(); }
  SignerStore t(gF); t.begin("signer", true);
  TEST_ASSERT_EQUAL(kStoreVaultLen, t.getBytes("vault2", back, sizeof back));
  TEST_ASSERT_EQUAL_MEMORY(v, back, sizeof v);
  TEST_ASSERT_EQUAL(2, t.getUChar("fails", 0));
  TEST_ASSERT_EQUAL(0, t.getBytesLength("vault"));
}

static void test_auto_lock_choice_survives_a_restart_and_a_wipe() {
  { SignerStore s(gF); s.begin("signer", false);
    TEST_ASSERT_EQUAL(0, s.getUChar("autolock", 0));  // never chosen
    TEST_ASSERT_EQUAL(1, s.putUChar("autolock", 2)); s.end(); }
  { SignerStore t(gF); t.begin("signer", true);
    TEST_ASSERT_EQUAL(2, t.getUChar("autolock", 0)); }
  { SignerStore w(gF); w.begin("signer", false); TEST_ASSERT_TRUE(w.clear()); w.end(); }
  SignerStore u(gF); u.begin("signer", true);
  TEST_ASSERT_EQUAL(0, u.getUChar("autolock", 0));  // a wiped board forgets it
}

static void test_read_only_cannot_write() {
  SignerStore s(gF); s.begin("signer", true);
  uint8_t v[kStoreVaultLen]; fill(v, 1);
  TEST_ASSERT_EQUAL(0, s.putBytes("vault", v, sizeof v));
  TEST_ASSERT_EQUAL(0, s.putUChar("fails", 1));
}

static void test_only_one_sector_holds_data_at_rest() {
  SignerStore s(gF); s.begin("signer", false);
  uint8_t v[kStoreVaultLen]; fill(v, 1);
  for (int i = 0; i < 5; i++) s.putBytes("vault", v, sizeof v);
  int used = 0;
  for (int sec = 0; sec < 2; sec++) { bool blank = true;
    for (size_t i = 0; i < kStoreSector; i++) if (gF->mem[sec * kStoreSector + i] != 0xFF) blank = false;
    if (!blank) used++; }
  TEST_ASSERT_EQUAL(1, used);
}

static void test_clear_leaves_no_vault_bytes_in_flash() {
  uint8_t v[kStoreVaultLen]; fill(v, 77);
  SignerStore s(gF); s.begin("signer", false);
  s.putBytes("vault", v, sizeof v);
  TEST_ASSERT_TRUE(s.clear());
  for (size_t i = 0; i + kStoreVaultLen <= sizeof gF->mem; i++)
    TEST_ASSERT_NOT_EQUAL(0, memcmp(gF->mem + i, v, kStoreVaultLen));
  SignerStore t(gF); t.begin("signer", true);
  TEST_ASSERT_EQUAL(0, t.getBytesLength("vault"));
}

static void test_power_cut_during_save_keeps_the_old_value() {
  uint8_t a[kStoreVaultLen], b[kStoreVaultLen], back[kStoreVaultLen];
  fill(a, 1); fill(b, 100);
  SignerStore s(gF); s.begin("signer", false);
  TEST_ASSERT_EQUAL(kStoreVaultLen, s.putBytes("vault", a, sizeof a));
  gF->writesLeft = 0;  // the next write fails, as if power went away
  TEST_ASSERT_EQUAL(0, s.putBytes("vault", b, sizeof b));
  gF->writesLeft = 1000;
  SignerStore t(gF); t.begin("signer", true);
  TEST_ASSERT_EQUAL(kStoreVaultLen, t.getBytes("vault", back, sizeof back));
  TEST_ASSERT_EQUAL_MEMORY(a, back, sizeof a);
}

static void test_corrupt_record_is_ignored_not_trusted() {
  uint8_t v[kStoreVaultLen], back[kStoreVaultLen]; fill(v, 5);
  SignerStore s(gF); s.begin("signer", false); s.putBytes("vault", v, sizeof v);
  for (int sec = 0; sec < 2; sec++) gF->mem[sec * kStoreSector + 20] ^= 0x01;  // flip a bit
  SignerStore t(gF); t.begin("signer", true);
  TEST_ASSERT_EQUAL(0, t.getBytes("vault", back, sizeof back));
}

static void test_remove_plain_seed_keeps_vault() {
  uint8_t v[kStoreVaultLen], seed[64]; fill(v, 3); memset(seed, 7, 64);
  SignerStore s(gF); s.begin("signer", false);
  s.putBytes("vault", v, sizeof v); s.putBytes("seed", seed, 64);
  TEST_ASSERT_TRUE(s.isKey("seed")); TEST_ASSERT_TRUE(s.remove("seed"));
  TEST_ASSERT_FALSE(s.isKey("seed")); TEST_ASSERT_EQUAL(kStoreVaultLen, s.getBytesLength("vault"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_blank_flash_is_an_empty_store);
  RUN_TEST(test_values_survive_a_restart);
  RUN_TEST(test_auto_lock_choice_survives_a_restart_and_a_wipe);
  RUN_TEST(test_read_only_cannot_write);
  RUN_TEST(test_only_one_sector_holds_data_at_rest);
  RUN_TEST(test_clear_leaves_no_vault_bytes_in_flash);
  RUN_TEST(test_power_cut_during_save_keeps_the_old_value);
  RUN_TEST(test_corrupt_record_is_ignored_not_trusted);
  RUN_TEST(test_remove_plain_seed_keeps_vault);
  return UNITY_END();
}
