// Runs on your computer, no board needed:  pio test -e native
#include <unity.h>

#include "pair_window.h"

void setUp() {}
void tearDown() {}

// Keeps the button in one state from `from` to `to`, like loop() sampling it every 10 ms.
// Returns how many times the hold opened the window.
static int feed(PairWindow& w, bool down, uint32_t from, uint32_t to) {
  int opened = 0;
  for (uint32_t t = from; t <= to; t += 10) opened += w.update(down, t);
  return opened;
}

static void test_closed_until_held() {
  PairWindow w;
  feed(w, false, 0, 10000);
  TEST_ASSERT_FALSE(w.isOpen(10000));
}

static void test_three_second_hold_opens_once() {
  PairWindow w;
  feed(w, false, 0, 100);
  TEST_ASSERT_EQUAL_INT(1, feed(w, true, 1000, 9000));
  TEST_ASSERT_TRUE(w.isOpen(9000));
}

static void test_short_presses_do_not_open() {
  PairWindow w;
  feed(w, false, 0, 100);
  feed(w, true, 200, 2900);
  feed(w, false, 2910, 2910);
  feed(w, true, 2920, 5600);
  TEST_ASSERT_FALSE(w.isOpen(5600));
}

static void test_button_down_from_the_start_never_counts() {
  PairWindow w;
  TEST_ASSERT_EQUAL_INT(0, feed(w, true, 0, 10000));
}

static void test_window_expires_after_a_minute() {
  PairWindow w;
  feed(w, false, 0, 100);
  feed(w, true, 1000, 4000);  // opens at 4000
  feed(w, false, 4010, 4100);
  TEST_ASSERT_TRUE(w.isOpen(4000 + kPairWindowMs - 1));
  TEST_ASSERT_FALSE(w.isOpen(4000 + kPairWindowMs));
  // Still closed when the millisecond counter has gone all the way round.
  w.update(false, 4000 + kPairWindowMs);
  TEST_ASSERT_FALSE(w.isOpen(4000));
}

static void test_close_shuts_it() {
  PairWindow w;
  feed(w, false, 0, 100);
  feed(w, true, 1000, 4000);
  w.close();
  TEST_ASSERT_FALSE(w.isOpen(4010));
}

// A press that approved a signature and is still held must not turn into a pairing hold.
static void test_held_across_resync_never_counts() {
  PairWindow w;
  feed(w, false, 0, 100);
  w.resync(true);
  TEST_ASSERT_EQUAL_INT(0, feed(w, true, 200, 10000));
  feed(w, false, 10010, 10100);
  TEST_ASSERT_EQUAL_INT(1, feed(w, true, 10200, 13300));
}

static void test_approval_needs_a_new_press() {
  FreshPress p;
  for (uint32_t t = 0; t < 5000; t += 10) TEST_ASSERT_FALSE(p.update(true, t));
  TEST_ASSERT_FALSE(p.update(false, 5000));
  TEST_ASSERT_FALSE(p.update(true, 5010));  // contact bounce, not a release
  for (uint32_t t = 5020; t <= 5100; t += 10) TEST_ASSERT_FALSE(p.update(false, t));
  TEST_ASSERT_TRUE(p.update(true, 5110));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_closed_until_held);
  RUN_TEST(test_three_second_hold_opens_once);
  RUN_TEST(test_short_presses_do_not_open);
  RUN_TEST(test_button_down_from_the_start_never_counts);
  RUN_TEST(test_window_expires_after_a_minute);
  RUN_TEST(test_close_shuts_it);
  RUN_TEST(test_held_across_resync_never_counts);
  RUN_TEST(test_approval_needs_a_new_press);
  return UNITY_END();
}
