// Runs on your computer, no board needed:  pio test -e native
#include <unity.h>

#include "qr_text.h"

void setUp() {}
void tearDown() {}

static const char* kAddr = "HAgk14JpMQLgt6rVgv7cBQFJWFto5Dqxi472uT3DKpqk";  // 44 letters, a real-shaped address

void test_prefix_and_address_only() {
  char out[64];
  TEST_ASSERT_TRUE(receiveQrText(kAddr, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("solana:HAgk14JpMQLgt6rVgv7cBQFJWFto5Dqxi472uT3DKpqk", out);
}

void test_longest_address_fits_in_the_buffer_the_screen_uses() {
  char longest[45];
  memset(longest, 'z', 44);
  longest[44] = 0;
  char out[64];
  TEST_ASSERT_TRUE(receiveQrText(longest, out, sizeof out));
  TEST_ASSERT_EQUAL_UINT(7 + 44, strlen(out));
}

void test_too_small_a_buffer_gives_empty_not_half_a_link() {
  char out[10];
  TEST_ASSERT_FALSE(receiveQrText(kAddr, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
}

void test_empty_null_and_odd_characters_are_refused() {
  char out[64];
  TEST_ASSERT_FALSE(receiveQrText("", out, sizeof out));
  TEST_ASSERT_FALSE(receiveQrText(nullptr, out, sizeof out));
  TEST_ASSERT_FALSE(receiveQrText("abc?amount=5", out, sizeof out));  // nothing may sneak in an amount
  TEST_ASSERT_FALSE(receiveQrText("abc 123", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_prefix_and_address_only);
  RUN_TEST(test_longest_address_fits_in_the_buffer_the_screen_uses);
  RUN_TEST(test_too_small_a_buffer_gives_empty_not_half_a_link);
  RUN_TEST(test_empty_null_and_odd_characters_are_refused);
  return UNITY_END();
}
