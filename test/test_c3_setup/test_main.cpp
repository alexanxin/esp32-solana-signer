// Runs on your computer, no board needed:  pio test -e native
#include <string>
#include <vector>
#include <string.h>
#include <unity.h>

#include "bip39.h"
#include "c3_setup.h"

static std::vector<std::string> gOut;
static int gSaves;
static uint8_t gSavedSeed[64];
static uint8_t gCounter;

static void say(const char* l, void*) { gOut.push_back(l); }
static void rnd(uint8_t* out, size_t n, void*) { for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(gCounter++ * 37 + 11); }
static bool save(const uint8_t seed[64], void*) { gSaves++; memcpy(gSavedSeed, seed, 64); return true; }
static SetupHooks hooks() { return SetupHooks{say, rnd, save, nullptr}; }

void setUp() { gOut.clear(); gSaves = 0; gCounter = 0; }
void tearDown() {}

static bool saw(const char* needle) { for (auto& l : gOut) if (l.find(needle) != std::string::npos) return true; return false; }

// Reads the numbered words the board printed and the three positions it asks for.
static void readWords(std::string words[24], int ask[3]) {
  for (auto& l : gOut) {
    int n; char w[16];
    if (sscanf(l.c_str(), "SETUP> %d %15s", &n, w) == 2 && n >= 1 && n <= 24) words[n - 1] = w;
    if (sscanf(l.c_str(), "SETUP> CHECK %d %d %d", &ask[0], &ask[1], &ask[2]) == 3) {}
  }
}
static std::string checkLine(std::string words[24], int ask[3]) {
  return "CHECK " + words[ask[0] - 1] + " " + words[ask[1] - 1] + " " + words[ask[2] - 1];
}

static void test_full_flow_saves_the_seed_from_the_shown_words() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0);
  TEST_ASSERT_TRUE(saw("press BOOT"));
  s.onBoot(1000);
  std::string w[24]; int a[3] = {0, 0, 0}; readWords(w, a);
  for (auto& x : w) TEST_ASSERT_TRUE(x.size() > 0);
  TEST_ASSERT_TRUE(a[0] < a[1] && a[1] < a[2] && a[0] >= 1 && a[2] <= 24);
  TEST_ASSERT_EQUAL(0, gSaves);  // nothing saved before the check
  s.onLine(checkLine(w, a).c_str(), 2000);
  TEST_ASSERT_EQUAL(1, gSaves);
  TEST_ASSERT_TRUE(saw("DONE"));
  TEST_ASSERT_TRUE(s.done());
  TEST_ASSERT_FALSE(s.busy());  // the blue LED stops blinking once setup is finished
  // the saved seed is exactly what the shown words give (so Phantom etc. match)
  uint16_t idx[24]; for (int i = 0; i < 24; i++) idx[i] = (uint16_t)bip39Find(w[i].c_str());
  TEST_ASSERT_TRUE(bip39ChecksumOk(idx));
  uint8_t want[64]; bip39ToSeed(idx, "", want);
  TEST_ASSERT_EQUAL_MEMORY(want, gSavedSeed, 64);
}

static void test_board_with_a_wallet_refuses() {
  RecoverySetup s(hooks(), true);
  s.onLine("SETUP", 0);
  TEST_ASSERT_TRUE(saw("ERR"));
  s.onBoot(10);
  TEST_ASSERT_FALSE(s.busy());
  TEST_ASSERT_FALSE(saw("WORDS"));
}

static void test_setup_allowed_again_after_the_wallet_is_erased() {
  RecoverySetup s(hooks(), true);
  s.onLine("SETUP", 0);
  TEST_ASSERT_TRUE(saw("ERR"));
  s.setWalletExists(false);  // e.g. 5 wrong passphrases wiped the board
  s.onLine("SETUP", 10);
  TEST_ASSERT_TRUE(s.busy());
}

static void test_boot_without_setup_shows_nothing() {
  RecoverySetup s(hooks(), false);
  s.onBoot(5);
  TEST_ASSERT_EQUAL(0, (int)gOut.size());
}

static void test_three_wrong_checks_wipe_and_save_nothing() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0); s.onBoot(1);
  for (int i = 0; i < 3; i++) s.onLine("CHECK abandon abandon abandon", 10 + i);
  TEST_ASSERT_TRUE(saw("FAILED"));
  TEST_ASSERT_EQUAL(0, gSaves);
  TEST_ASSERT_FALSE(s.busy());
  // a late right answer does nothing now
  s.onLine("CHECK a b c", 99);
  TEST_ASSERT_EQUAL(0, gSaves);
}

static void test_boot_not_pressed_in_time_times_out() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0);
  s.tick(kSetupBootWaitMs + 1);
  TEST_ASSERT_TRUE(saw("BOOT not pressed"));
  s.onBoot(kSetupBootWaitMs + 2);
  TEST_ASSERT_FALSE(saw("WORDS"));
}

static void test_session_timeout_wipes_words() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0); s.onBoot(1);
  std::string w[24]; int a[3] = {}; readWords(w, a);
  s.tick(kSetupSessionMs + 5);
  s.onLine(checkLine(w, a).c_str(), kSetupSessionMs + 6);
  TEST_ASSERT_EQUAL(0, gSaves);
}

static void test_cancel_saves_nothing() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0); s.onBoot(1); s.onLine("CANCEL", 2);
  TEST_ASSERT_FALSE(s.busy()); TEST_ASSERT_EQUAL(0, gSaves);
}

static void test_words_are_printed_once() {
  RecoverySetup s(hooks(), false);
  s.onLine("SETUP", 0); s.onBoot(1);
  s.onLine("CHECK abandon abandon abandon", 2);  // one wrong check, asks again
  int numbered = 0;
  for (auto& l : gOut) { int n; char w[16]; if (sscanf(l.c_str(), "SETUP> %d %15s", &n, w) == 2 && n >= 1 && n <= 24 && l.find("CHECK") == std::string::npos) numbered++; }
  TEST_ASSERT_EQUAL(24, numbered);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_full_flow_saves_the_seed_from_the_shown_words);
  RUN_TEST(test_board_with_a_wallet_refuses);
  RUN_TEST(test_setup_allowed_again_after_the_wallet_is_erased);
  RUN_TEST(test_boot_without_setup_shows_nothing);
  RUN_TEST(test_three_wrong_checks_wipe_and_save_nothing);
  RUN_TEST(test_boot_not_pressed_in_time_times_out);
  RUN_TEST(test_session_timeout_wipes_words);
  RUN_TEST(test_cancel_saves_nothing);
  RUN_TEST(test_words_are_printed_once);
  return UNITY_END();
}
