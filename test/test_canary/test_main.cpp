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
  return UNITY_END();
}
