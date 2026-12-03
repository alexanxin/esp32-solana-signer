// Runs on your computer, no board needed:  pio test -e native
#include <string.h>
#include <unity.h>

#include "canary.h"

static const char* kA = "G2aEGJFQYQUQPMmUT7RAnqFBX3hvHjENQ1GcUQDZ8EPB";
static const char* kB = "C77JeUzT4mWdRk2LxVbP9fHcQe6NaZ3tYp8GNo8s1111";

void setUp() {}
void tearDown() {}

static CanaryState two() {
  CanaryState s;
  char list[100];
  snprintf(list, sizeof list, "%s, %s", kA, kB);
  TEST_ASSERT_TRUE(canaryParseList(list, &s));
  return s;
}

// Feeds a getMultipleAccounts "result" with these balances (-1 = null, no account).
static int feed(CanaryState* s, long long a, long long b, int net = 0) {
  char json[200];
  char va[40], vb[40];
  if (a < 0) snprintf(va, sizeof va, "null"); else snprintf(va, sizeof va, "{\"lamports\":%lld}", a);
  if (b < 0) snprintf(vb, sizeof vb, "null"); else snprintf(vb, sizeof vb, "{\"lamports\":%lld}", b);
  snprintf(json, sizeof json, "{\"context\":{\"slot\":1},\"value\":[%s,%s]}", va, vb);
  JsonDocument doc;
  deserializeJson(doc, json);
  return canaryApply(doc.as<JsonVariantConst>(), net, s);
}

void test_addresses() {
  TEST_ASSERT_TRUE(canaryValidAddress(kA));
  TEST_ASSERT_TRUE(canaryValidAddress("11111111111111111111111111111111"));
  TEST_ASSERT_FALSE(canaryValidAddress("short"));
  TEST_ASSERT_FALSE(canaryValidAddress("G2aEGJFQYQUQPMmUT7RAnqFBX3hvHjENQ1GcUQDZ8EP0"));  // 0
  TEST_ASSERT_FALSE(canaryValidAddress("G2aEGJFQYQUQPMmUT7RAnqFBX3hvHjENQ1GcUQDZ8EPl"));  // l
}

void test_parse_list() {
  CanaryState s;
  char list[200];
  snprintf(list, sizeof list, "\n %s\r\n%s,%s ", kA, kB, kA);  // the duplicate is dropped
  TEST_ASSERT_TRUE(canaryParseList(list, &s));
  TEST_ASSERT_EQUAL(2, s.count);
  TEST_ASSERT_EQUAL_STRING(kA, s.addr[0]);
  TEST_ASSERT_EQUAL_STRING(kB, s.addr[1]);
  TEST_ASSERT_TRUE(canaryParseList("", &s));
  TEST_ASSERT_EQUAL(0, s.count);
  // A bad entry leaves the old list alone.
  CanaryState keep = two();
  TEST_ASSERT_FALSE(canaryParseList("not-an-address", &keep));
  TEST_ASSERT_EQUAL(2, keep.count);
  // Five is too many.
  snprintf(list, sizeof list, "%s 11111111111111111111111111111112 11111111111111111111111111111113 "
           "11111111111111111111111111111114 11111111111111111111111111111115", kA);
  TEST_ASSERT_FALSE(canaryParseList(list, &keep));
}

void test_list_text_roundtrip() {
  CanaryState s = two(), back;
  char text[200];
  canaryListText(s, text, sizeof text);
  TEST_ASSERT_TRUE(canaryParseList(text, &back));
  TEST_ASSERT_EQUAL(2, back.count);
  TEST_ASSERT_EQUAL_STRING(kB, back.addr[1]);
}

void test_body() {
  CanaryState s = two();
  char body[300];
  TEST_ASSERT_GREATER_THAN(0, canaryBody(s, body, sizeof body));
  JsonDocument doc;
  TEST_ASSERT_FALSE(deserializeJson(doc, body));  // valid JSON
  TEST_ASSERT_EQUAL_STRING("getMultipleAccounts", doc["method"]);
  TEST_ASSERT_EQUAL_STRING(kB, doc["params"][0][1]);
  TEST_ASSERT_EQUAL(0, doc["params"][1]["dataSlice"]["length"].as<int>());
  TEST_ASSERT_EQUAL(0, canaryBody(s, body, 40));  // too small: 0, not half a request
}

void test_rule() {
  TEST_ASSERT_FALSE(canaryIsDrained(0, 0));            // never had money
  TEST_ASSERT_FALSE(canaryIsDrained(1000000, 999000));  // a dust fee
  TEST_ASSERT_TRUE(canaryIsDrained(1000000, 0));        // emptied
  TEST_ASSERT_TRUE(canaryIsDrained(1000000, 400000));   // most of it gone
}

void test_quiet_then_drained() {
  CanaryState s = two();
  TEST_ASSERT_EQUAL(0, feed(&s, 1200000, 5000000));
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0, feed(&s, 1200000, 6000000));  // a top-up raises the baseline
  TEST_ASSERT_EQUAL(6000000ULL, s.baseline[0][1]);
  TEST_ASSERT_EQUAL(1, feed(&s, 1200000, -1));       // B emptied and closed
  TEST_ASSERT_TRUE(canaryAlarm(s));
  TEST_ASSERT_TRUE(s.drained[1]);
  TEST_ASSERT_EQUAL(0, feed(&s, 1200000, -1));       // still tripped, but not "new"
  TEST_ASSERT_EQUAL(1, canaryDrainedCount(s));
}

void test_unfunded_canary_never_trips() {
  CanaryState s = two();
  TEST_ASSERT_EQUAL(0, feed(&s, -1, -1));
  TEST_ASSERT_FALSE(canaryAlarm(s));
}

void test_acknowledge() {
  CanaryState s = two();
  feed(&s, 1200000, 5000000);
  feed(&s, 0, 5000000);
  TEST_ASSERT_TRUE(canaryAlarm(s));
  canaryAcknowledge(&s);
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0, feed(&s, 0, 5000000));  // the emptied one can't trip again
  TEST_ASSERT_EQUAL(1, feed(&s, 0, 0));        // the other one still guards
}

void test_bad_answer() {
  CanaryState s = two();
  JsonDocument doc;
  deserializeJson(doc, R"({"value":[{"lamports":5}]})");  // one value for two canaries
  TEST_ASSERT_EQUAL(-1, canaryApply(doc.as<JsonVariantConst>(), 0, &s));
  deserializeJson(doc, R"({"oops":1})");
  TEST_ASSERT_EQUAL(-1, canaryApply(doc.as<JsonVariantConst>(), 0, &s));
}

// Settings > Network switches between mainnet and devnet. A canary funded on mainnet is
// empty on devnet: that must not look like a drain, in either direction.
void test_network_switch_is_not_a_drain() {
  CanaryState s = two();
  TEST_ASSERT_EQUAL(0, feed(&s, 1200000, 5000000, 0));  // mainnet: both funded
  TEST_ASSERT_EQUAL(0, feed(&s, -1, -1, 1));            // devnet: nothing there
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0, feed(&s, 1200000, 5000000, 0));  // back on mainnet: still quiet
  TEST_ASSERT_EQUAL(1, feed(&s, 1200000, 0, 0));        // a real drain still trips
}

// A drain that happened while you looked at devnet is caught when you switch back.
void test_drain_while_on_other_network() {
  CanaryState s = two();
  feed(&s, 1200000, 5000000, 0);
  feed(&s, -1, -1, 1);
  TEST_ASSERT_EQUAL(1, feed(&s, 0, 5000000, 0));
  canaryAcknowledge(&s);
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0ULL, s.baseline[0][0]);  // accepted at its new (empty) balance
}

// The bad-answer and wrong-network checks happen before anything changes.
void test_bad_network() {
  CanaryState s = two();
  TEST_ASSERT_EQUAL(-1, feed(&s, 1200000, 5000000, 2));
  TEST_ASSERT_EQUAL(0ULL, s.baseline[0][0]);
}

// ---- The Fortress vault ----------------------------------------------------------------

static const char* kVault = "9xQeWvG816bUx9EPjHmaT23yvVM2ZWbrrpZb9PusVFin";

// The 99 bytes we ask for (vault offsets 88..186), as base64: frozen at [0], set up at [98].
static void vaultSlice(bool frozen, bool setUp, char out[140]) {
  uint8_t b[99] = {0};
  b[0] = frozen;
  b[98] = setUp;
  static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int n = 0;
  for (int i = 0; i < 99; i += 3) {
    uint32_t v = b[i] << 16 | b[i + 1] << 8 | b[i + 2];
    for (int j = 3; j >= 0; j--) out[n++] = k[v >> (6 * j) & 63];
  }
  out[n] = '\0';
}

// One canary (kA, 1 SOL) plus the vault, as getMultipleAccounts answers.
static int feedVault(CanaryState* s, const char* owner, bool frozen, bool setUp) {
  char slice[140], json[600];
  vaultSlice(frozen, setUp, slice);
  snprintf(json, sizeof json,
           R"({"context":{"slot":1},"value":[{"lamports":1000000000,"owner":"11111111111111111111111111111111","data":["","base64"]},)"
           R"({"lamports":5000000,"owner":"%s","data":["%s","base64"]}]})",
           owner, slice);
  JsonDocument doc;
  deserializeJson(doc, json);
  return canaryApply(doc.as<JsonVariantConst>(), 0, s);
}

static CanaryState withVault() {
  CanaryState s;
  TEST_ASSERT_TRUE(canaryParseList(kA, &s));
  TEST_ASSERT_TRUE(canaryParseVault(kVault, &s));
  return s;
}

void test_vault_field() {
  CanaryState s = withVault();
  TEST_ASSERT_EQUAL_STRING(kVault, s.vault);
  TEST_ASSERT_FALSE(canaryParseVault("nope", &s));
  TEST_ASSERT_FALSE(canaryParseVault("11111111111111111111111111111112 11111111111111111111111111111113", &s));
  TEST_ASSERT_EQUAL_STRING(kVault, s.vault);  // a bad entry changes nothing
  TEST_ASSERT_TRUE(canaryParseVault("  ", &s));
  TEST_ASSERT_EQUAL_STRING("", s.vault);
}

void test_vault_body() {
  CanaryState s = withVault();
  char body[600];
  TEST_ASSERT_TRUE(canaryBody(s, body, sizeof body) > 0);
  TEST_ASSERT_NOT_NULL(strstr(body, kVault));
  TEST_ASSERT_NOT_NULL(strstr(body, R"("offset":88,"length":99)"));
  CanaryState plain = two();  // no vault: no data asked at all
  canaryBody(plain, body, sizeof body);
  TEST_ASSERT_NOT_NULL(strstr(body, R"("length":0)"));
}

void test_vault_open_then_frozen() {
  CanaryState s = withVault();
  TEST_ASSERT_EQUAL(0, feedVault(&s, kFortressProgram, false, true));
  TEST_ASSERT_EQUAL(1, s.vaultSeen);
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(1, feedVault(&s, kFortressProgram, true, true));
  TEST_ASSERT_TRUE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0, canaryDrainedCount(s));  // no canary drained: it's the vault
  TEST_ASSERT_EQUAL(0, feedVault(&s, kFortressProgram, true, true));  // not "new" again
  canaryAcknowledge(&s);
  TEST_ASSERT_FALSE(canaryAlarm(s));
  TEST_ASSERT_EQUAL(0, feedVault(&s, kFortressProgram, true, true));  // stays frozen: quiet
  TEST_ASSERT_FALSE(canaryAlarm(s));
}

void test_vault_imposters_never_ring() {
  CanaryState s = withVault();
  // Not the Fortress program's account, or not set up: "frozen" byte means nothing.
  TEST_ASSERT_EQUAL(0, feedVault(&s, "11111111111111111111111111111111", true, true));
  TEST_ASSERT_EQUAL(0, s.vaultSeen);
  TEST_ASSERT_EQUAL(0, feedVault(&s, kFortressProgram, true, false));
  TEST_ASSERT_FALSE(canaryAlarm(s));
  // The vault missing from the answer = bad answer, nothing changes.
  JsonDocument doc;
  deserializeJson(doc, R"({"value":[{"lamports":1000000000}]})");
  TEST_ASSERT_EQUAL(-1, canaryApply(doc.as<JsonVariantConst>(), 0, &s));
}

void test_new_vault_starts_fresh() {
  CanaryState s = withVault();
  feedVault(&s, kFortressProgram, true, true);
  canaryAcknowledge(&s);
  TEST_ASSERT_TRUE(s.vaultAcked);
  TEST_ASSERT_TRUE(canaryParseVault(kVault, &s));  // same address: still acknowledged
  TEST_ASSERT_TRUE(s.vaultAcked);
  TEST_ASSERT_TRUE(canaryParseVault(kB, &s));      // another vault: watched from scratch
  TEST_ASSERT_FALSE(s.vaultAcked);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_addresses);
  RUN_TEST(test_parse_list);
  RUN_TEST(test_list_text_roundtrip);
  RUN_TEST(test_body);
  RUN_TEST(test_rule);
  RUN_TEST(test_quiet_then_drained);
  RUN_TEST(test_unfunded_canary_never_trips);
  RUN_TEST(test_acknowledge);
  RUN_TEST(test_bad_answer);
  RUN_TEST(test_network_switch_is_not_a_drain);
  RUN_TEST(test_drain_while_on_other_network);
  RUN_TEST(test_bad_network);
  RUN_TEST(test_vault_field);
  RUN_TEST(test_vault_body);
  RUN_TEST(test_vault_open_then_frozen);
  RUN_TEST(test_vault_imposters_never_ring);
  RUN_TEST(test_new_vault_starts_fresh);
  return UNITY_END();
}
