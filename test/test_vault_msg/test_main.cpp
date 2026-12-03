// Runs on your computer, no board needed:  pio test -e native -f test_vault_msg
#include <string.h>
#include <unity.h>

#include "vault_msg.h"

static uint8_t gMsg[kVaultMessageSize];

static void build(const char* tag, uint64_t lamports, uint64_t counter) {
  memcpy(gMsg, tag, 14);
  memset(gMsg + 14, 0xAA, 32);  // vault
  memset(gMsg + 46, 0xBB, 32);  // to
  for (int i = 0; i < 8; i++) gMsg[78 + i] = (uint8_t)(lamports >> (8 * i));
  for (int i = 0; i < 8; i++) gMsg[86 + i] = (uint8_t)(counter >> (8 * i));
}

void setUp() {}
void tearDown() {}

// The same bytes the vault program builds (Vault::spend_message in programs/fortress).
static void test_reads_a_spend() {
  build("fortress-spend", 1500000000ull, 7);  // 1.5 SOL, 8th action
  VaultRequest r;
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r));
  TEST_ASSERT_TRUE(r.kind == VaultRequest::kSpend);
  TEST_ASSERT_TRUE(r.lamports == 1500000000ull);
  TEST_ASSERT_TRUE(r.counter == 7);
  TEST_ASSERT_EQUAL_UINT8(0xAA, r.vault[0]);
  TEST_ASSERT_EQUAL_UINT8(0xBB, r.to[31]);
}

static void test_reads_the_other_kinds() {
  VaultRequest r;
  build("fortress-cnclr", 0, 1);
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kStopRescue);
  build("fortress-rskey", 0, 1);
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kNewRescueKey);
  build("fortress-close", 0, 1);
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kClose);
  build("fortress-canry", 0, 1);
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kAddCanary);
  build("fortress-rlink", 0, 1);
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kLinkBackup);
}

// A cancel names the waiting withdrawal it stops, amount included.
static void test_reads_a_cancel() {
  VaultRequest r;
  build("fortress-cancl", 50000000000ull, 3);  // 50 SOL
  TEST_ASSERT_TRUE(parseVaultMessage(gMsg, sizeof gMsg, &r) && r.kind == VaultRequest::kCancel);
  TEST_ASSERT_TRUE(r.lamports == 50000000000ull);
}

// Anything else is refused: wrong tag, wrong length, an amount where none belongs.
static void test_refuses_odd_shapes() {
  VaultRequest r;
  build("fortress-spenx", 1, 1);
  TEST_ASSERT_FALSE(parseVaultMessage(gMsg, sizeof gMsg, &r));
  build("fortress-spend", 1, 1);
  TEST_ASSERT_FALSE(parseVaultMessage(gMsg, sizeof gMsg - 1, &r));
  build("fortress-close", 5, 1);
  TEST_ASSERT_FALSE(parseVaultMessage(gMsg, sizeof gMsg, &r));
  build("fortress-canry", 5, 1);
  TEST_ASSERT_FALSE(parseVaultMessage(gMsg, sizeof gMsg, &r));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_a_spend);
  RUN_TEST(test_reads_the_other_kinds);
  RUN_TEST(test_reads_a_cancel);
  RUN_TEST(test_refuses_odd_shapes);
  return UNITY_END();
}
