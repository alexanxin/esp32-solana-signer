// Runs on your computer, no board needed:  pio test -e native
#include <initializer_list>
#include <string.h>
#include <unity.h>

#include "apdu.h"
#include "keys.h"
#include "lock_state.h"

static const uint8_t kSeed[64] = {1, 2, 3};

// A fake board: the lock hooks talk to these variables.
static bool gLocked;
static int gUnlockResult, gTries, gUsed, gLockCalls;
static char gSeenPass[80];
static bool fLocked() { return gLocked; }
static int fUnlock(const char* p, size_t) {
  strncpy(gSeenPass, p, sizeof gSeenPass - 1);
  if (gUnlockResult == 0) gLocked = false;
  return gUnlockResult;
}
static void fLock() { gLocked = true; gLockCalls++; }
static void fUsed() { gUsed++; }
static int fTries() { return gTries; }
static int gMinutes = 5;
static bool gSaveOk = true;
static int fMinutes() { return gMinutes; }
static bool fSetMinutes(uint8_t m) { if (!gSaveOk) return false; gMinutes = m; return true; }
static const LockHooks kHooks = {fLocked, fUnlock, fLock, fUsed, fTries, fMinutes, fSetMinutes};

void setUp() {
  setSeed(kSeed);
  gMinutes = 5; gSaveOk = true;
  gLocked = true; gUnlockResult = 0; gTries = 5; gUsed = 0; gLockCalls = 0; gSeenPass[0] = 0;
  setLockHooks(&kHooks);
}
void tearDown() { setLockHooks(nullptr); }

static uint16_t sw(const uint8_t* out, size_t n) { return (out[n - 2] << 8) | out[n - 1]; }

static size_t run(const uint8_t* apdu, size_t len, uint8_t* out) {
  return handleApdu(apdu, len, out, 900);
}

static void test_locked_answers_5515_to_everything() {
  const uint8_t cmds[][5] = {{0xb0, 1, 0, 0, 0}, {0xe0, 4, 0, 0, 0}, {0xe0, 5, 0, 0, 0},
                             {0xe0, 6, 0, 0, 0}, {0xe0, 0x40, 0, 0, 0}, {0xe0, 0x99, 0, 0, 0},
                             {0x80, 1, 0, 0, 0}};
  uint8_t out[900];
  for (auto& c : cmds) {
    size_t n = run(c, 5, out);
    TEST_ASSERT_EQUAL_UINT(2, n);
    TEST_ASSERT_EQUAL_HEX16(0x5515, sw(out, n));
  }
}

static void test_unlocked_works_as_before() {
  gLocked = false;
  const uint8_t v[] = {0xb0, 0x01, 0, 0, 0};
  uint8_t out[900];
  size_t n = run(v, sizeof v, out);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
  TEST_ASSERT_TRUE(n > 2);
}

static void test_no_wallet_keeps_6985() {
  clearSeed();
  gLocked = false;  // "no wallet" is not "locked"
  const uint8_t pk[] = {0xe0, 0x05, 0, 0, 0};
  uint8_t out[900];
  size_t n = run(pk, sizeof pk, out);
  TEST_ASSERT_EQUAL_HEX16(0x6985, sw(out, n));
}

static void test_unlock_ok_then_normal() {
  const char* pass = "correct horse";
  uint8_t cmd[5 + 13] = {0xe0, 0x50, 0, 0, 13};
  memcpy(cmd + 5, pass, 13);
  uint8_t out[900];
  size_t n = run(cmd, sizeof cmd, out);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
  TEST_ASSERT_EQUAL_STRING(pass, gSeenPass);
  TEST_ASSERT_FALSE(gLocked);
}

static void test_wrong_passphrase_reports_tries() {
  gUnlockResult = 1; gTries = 3;
  const char* pass = "wrong guess";
  uint8_t cmd[5 + 11] = {0xe0, 0x50, 0, 0, 11};
  memcpy(cmd + 5, pass, 11);
  uint8_t out[900];
  size_t n = run(cmd, sizeof cmd, out);
  TEST_ASSERT_EQUAL_UINT(3, n);
  TEST_ASSERT_EQUAL_UINT8(3, out[0]);
  TEST_ASSERT_EQUAL_HEX16(0x6982, sw(out, n));
  TEST_ASSERT_TRUE(gLocked);
}

static void test_wiped_and_no_memory_codes() {
  uint8_t cmd[5 + 9] = {0xe0, 0x50, 0, 0, 9};
  memcpy(cmd + 5, "nine char", 9);
  uint8_t out[900];
  gUnlockResult = 2;
  TEST_ASSERT_EQUAL_HEX16(0x6a88, sw(out, run(cmd, sizeof cmd, out)));
  gUnlockResult = 3;
  TEST_ASSERT_EQUAL_HEX16(0x6a84, sw(out, run(cmd, sizeof cmd, out)));
}

// A passphrase that could never be right is refused without touching the try counter.
static void test_short_passphrase_is_not_counted() {
  uint8_t cmd[5 + 7] = {0xe0, 0x50, 0, 0, 7};
  memcpy(cmd + 5, "1234567", 7);
  uint8_t out[900];
  size_t n = run(cmd, sizeof cmd, out);
  TEST_ASSERT_EQUAL_HEX16(0x6a80, sw(out, n));
  TEST_ASSERT_EQUAL_STRING("", gSeenPass);  // the unlock hook was never called
}

static void test_lock_and_status() {
  gLocked = false; gTries = 4;
  uint8_t out[900];
  const uint8_t st[] = {0xe0, 0x52, 0, 0, 0};
  size_t n = run(st, sizeof st, out);
  TEST_ASSERT_EQUAL_UINT(4, n);
  TEST_ASSERT_EQUAL_UINT8(0, out[0]);
  TEST_ASSERT_EQUAL_UINT8(4, out[1]);
  const uint8_t lk[] = {0xe0, 0x51, 0, 0, 0};
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, run(lk, sizeof lk, out)));
  TEST_ASSERT_TRUE(gLocked);
  n = run(st, sizeof st, out);
  TEST_ASSERT_EQUAL_UINT8(1, out[0]);
}

static void test_only_signatures_count_as_use() {
  gLocked = false;
  uint8_t out[900];
  const uint8_t poll[] = {0xb0, 0x01, 0, 0, 0};
  const uint8_t cfg[] = {0xe0, 0x04, 0, 0, 0};
  run(poll, sizeof poll, out);
  run(cfg, sizeof cfg, out);
  TEST_ASSERT_EQUAL_INT(0, gUsed);  // a wallet polling forever must not keep it open
}

static void test_without_hooks_nothing_changes() {
  setLockHooks(nullptr);
  const uint8_t unlock[] = {0xe0, 0x50, 0, 0, 0};
  uint8_t out[900];
  size_t n = run(unlock, sizeof unlock, out);
  TEST_ASSERT_EQUAL_HEX16(0x6d00, sw(out, n));  // unknown instruction, as on the CYD
}

// Tally tells a Sigly Mini (C3) from a CYD by asking E0 52: it must answer in both states.
static void test_status_answers_locked_and_unlocked() {
  uint8_t out[900];
  const uint8_t st[] = {0xe0, 0x52, 0, 0, 0};
  gLocked = true; gTries = 2;
  size_t n = run(st, sizeof st, out);
  TEST_ASSERT_EQUAL_UINT(4, n);
  TEST_ASSERT_EQUAL_UINT8(1, out[0]);
  TEST_ASSERT_EQUAL_UINT8(2, out[1]);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
  gLocked = false; gTries = 5;
  n = run(st, sizeof st, out);
  TEST_ASSERT_EQUAL_UINT(4, n);
  TEST_ASSERT_EQUAL_UINT8(0, out[0]);
  TEST_ASSERT_EQUAL_UINT8(5, out[1]);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
}

// The CYD has no lock hooks: E0 52 is "unknown instruction" there, which is how Tally knows.
static void test_cyd_answers_unknown_to_status() {
  setLockHooks(nullptr);
  uint8_t out[900];
  const uint8_t st[] = {0xe0, 0x52, 0, 0, 0};
  size_t n = run(st, sizeof st, out);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_HEX16(0x6d00, sw(out, n));
}

static void test_passphrase_rules() {
  TEST_ASSERT_FALSE(c3PassphraseAllowed(nullptr));
  TEST_ASSERT_FALSE(c3PassphraseAllowed("1234567"));
  TEST_ASSERT_TRUE(c3PassphraseAllowed("12345678"));
  TEST_ASSERT_TRUE(c3PassphraseAllowed("four random words here"));
  TEST_ASSERT_FALSE(c3PassphraseAllowed("tab\there plus more"));
}

static void test_secret_apdu_detection() {
  const uint8_t unlock[] = {0xe0, 0x50, 0, 0, 3, 'a', 'b', 'c'};
  const uint8_t sign[] = {0xe0, 0x06, 0, 0, 0};
  TEST_ASSERT_TRUE(isSecretApdu(unlock, sizeof unlock));
  TEST_ASSERT_FALSE(isSecretApdu(sign, sizeof sign));
  TEST_ASSERT_FALSE(isSecretApdu(unlock, 1));
}

static void test_auto_lock_timing() {
  AutoLock a(1000);
  TEST_ASSERT_FALSE(a.due(5000));  // closed: never due
  a.open(100);
  TEST_ASSERT_FALSE(a.due(1099));
  TEST_ASSERT_TRUE(a.due(1100));
  a.used(1000);  // a signature restarts the clock
  TEST_ASSERT_FALSE(a.due(1999));
  TEST_ASSERT_TRUE(a.due(2000));
  a.close();
  TEST_ASSERT_FALSE(a.due(99999));
}

static void test_auto_lock_survives_millis_wrap() {
  AutoLock a(1000);
  a.open(0xFFFFFF00u);
  TEST_ASSERT_FALSE(a.due(0x000000F0u));  // 0x1F0 later
  TEST_ASSERT_TRUE(a.due(0x00000400u));   // 0x500 later
}

static void test_auto_lock_time_commands() {
  uint8_t out[900];
  const uint8_t get[] = {0xe0, 0x53, 0, 0, 0};
  // locked: not even readable, like everything else
  size_t n = run(get, sizeof get, out);
  TEST_ASSERT_EQUAL_HEX16(0x5515, sw(out, n));
  const uint8_t set2[] = {0xe0, 0x53, 0, 0, 1, 2};
  n = run(set2, sizeof set2, out);
  TEST_ASSERT_EQUAL_HEX16(0x5515, sw(out, n));
  TEST_ASSERT_EQUAL_INT(5, gMinutes);  // a locked board changed nothing
  gLocked = false;
  n = run(get, sizeof get, out);
  TEST_ASSERT_EQUAL_UINT(3, n);
  TEST_ASSERT_EQUAL_UINT8(5, out[0]);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
  n = run(set2, sizeof set2, out);
  TEST_ASSERT_EQUAL_UINT8(2, out[0]);
  TEST_ASSERT_EQUAL_HEX16(0x9000, sw(out, n));
  TEST_ASSERT_EQUAL_INT(2, gMinutes);
  for (uint8_t bad : {0, 3, 4, 15, 60, 255}) {
    const uint8_t cmd[] = {0xe0, 0x53, 0, 0, 1, bad};
    n = run(cmd, sizeof cmd, out);
    TEST_ASSERT_EQUAL_HEX16(0x6a80, sw(out, n));
  }
  TEST_ASSERT_EQUAL_INT(2, gMinutes);  // none of the bad ones changed it
  gSaveOk = false;
  const uint8_t set10[] = {0xe0, 0x53, 0, 0, 1, 10};
  n = run(set10, sizeof set10, out);
  TEST_ASSERT_EQUAL_HEX16(0x6f00, sw(out, n));
  TEST_ASSERT_EQUAL_INT(2, gMinutes);
  const uint8_t two[] = {0xe0, 0x53, 0, 0, 2, 5, 5};
  TEST_ASSERT_EQUAL_HEX16(0x6700, sw(out, run(two, sizeof two, out)));
}

static void test_auto_lock_choices_and_default() {
  TEST_ASSERT_EQUAL_UINT8(5, kC3AutoLockDefaultMin);
  for (uint8_t m : {1, 2, 5, 10}) TEST_ASSERT_TRUE(autoLockMinutesAllowed(m));
  for (uint8_t m : {0, 3, 15, 255}) TEST_ASSERT_FALSE(autoLockMinutesAllowed(m));
  TEST_ASSERT_EQUAL_UINT32(60000, autoLockMs(1));
  TEST_ASSERT_EQUAL_UINT32(600000, autoLockMs(10));
  TEST_ASSERT_EQUAL_UINT32(300000, autoLockMs(0));    // never chosen: the default
  TEST_ASSERT_EQUAL_UINT32(300000, autoLockMs(77));   // garbage in flash: the default
  AutoLock a;  // default-constructed uses the default time
  a.open(0);
  TEST_ASSERT_FALSE(a.due(299999));
  TEST_ASSERT_TRUE(a.due(300000));
  a.setIdleMs(autoLockMs(1));
  TEST_ASSERT_TRUE(a.due(60000));
}

static void test_default_is_five_minutes() {
  TEST_ASSERT_EQUAL_UINT(8, kC3PassphraseMin);
  TEST_ASSERT_EQUAL_INT(5, kC3MaxTries);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_locked_answers_5515_to_everything);
  RUN_TEST(test_unlocked_works_as_before);
  RUN_TEST(test_no_wallet_keeps_6985);
  RUN_TEST(test_unlock_ok_then_normal);
  RUN_TEST(test_wrong_passphrase_reports_tries);
  RUN_TEST(test_wiped_and_no_memory_codes);
  RUN_TEST(test_short_passphrase_is_not_counted);
  RUN_TEST(test_lock_and_status);
  RUN_TEST(test_only_signatures_count_as_use);
  RUN_TEST(test_without_hooks_nothing_changes);
  RUN_TEST(test_status_answers_locked_and_unlocked);
  RUN_TEST(test_cyd_answers_unknown_to_status);
  RUN_TEST(test_passphrase_rules);
  RUN_TEST(test_secret_apdu_detection);
  RUN_TEST(test_auto_lock_timing);
  RUN_TEST(test_auto_lock_survives_millis_wrap);
  RUN_TEST(test_auto_lock_time_commands);
  RUN_TEST(test_auto_lock_choices_and_default);
  RUN_TEST(test_default_is_five_minutes);
  return UNITY_END();
}
