#include "approve.h"

#include <Arduino.h>

#include "log.h"
#include "pair_window.h"

namespace {

// The BOOT button is on GPIO0 on the CYD (and most ESP32 boards), GPIO9 on the C3.
#ifdef BLEND_C3
constexpr int kBootButton = 9;
#else
constexpr int kBootButton = 0;
#endif

constexpr uint32_t kTimeoutMs = 30000;  // 30 seconds

#ifdef BLEND_C3
// The SuperMini's blue LED: lit when LOW. A DOUBLE flash (two quick flashes, then a long pause,
// repeating every 1.5 s) = "a transaction waits for your BOOT press".
// The other light patterns: one flash every 2 s = locked, slow blink = USB setup,
// fast steady blink = press BOOT again to ERASE.
constexpr int kBlueLed = 8;

// True while the light should be lit, t = milliseconds since waiting began.
bool doubleFlashOn(uint32_t t) {
  uint32_t p = t % 1500;                        // position inside one 1.5 s round
  return p < 120 || (p >= 300 && p < 420);      // flash, gap, flash, then a long dark pause
}
#endif

}  // namespace

bool bootButtonDown() {
  pinMode(kBootButton, INPUT_PULLUP);  // pressed = LOW, released = HIGH
  return digitalRead(kBootButton) == LOW;
}

// For now this is "blind signing": the board can't show WHAT it signs yet, only how big
// it is. Showing recipient + amount on the CYD screen comes later.
bool waitForApproval(const uint8_t* message, size_t len) {
  logHex(">>> SIGN REQUEST, message", message, len);
  Serial.println(">>> Press BOOT within 30 s to approve, or wait to refuse.");

  pinMode(kBootButton, INPUT_PULLUP);  // pressed = LOW, released = HIGH
  uint32_t start = millis();           // the time right now, in milliseconds

#ifdef BLEND_C3
  pinMode(kBlueLed, OUTPUT);
  digitalWrite(kBlueLed, HIGH);  // start dark; the loop below does the double flash
#endif

  // TODO(human): wait for the button, at most kTimeoutMs.
  //
  // In plain words:
  //   while less than kTimeoutMs has passed since start:
  //       if the button reads LOW  -> print "approved" and return true
  //       wait 10 ms
  //   (the loop ended, so time ran out) -> print "timed out" and return false
  //
  // The C pieces you need:
  //   while (millis() - start < kTimeoutMs) { ... }    repeats the { } part
  //   if (digitalRead(kBootButton) == LOW) { ... }      runs the { } part only if pressed
  //   Serial.println("approved");                       prints a line
  //   delay(10);                                        waits 10 ms
  //   return true;  /  return false;                    ends the function with an answer




  (void)start;
  FreshPress press;  // a button already held (for pairing) approves nothing: release first
while (millis() - start < kTimeoutMs) {
#ifdef BLEND_C3
  digitalWrite(kBlueLed, doubleFlashOn(millis() - start) ? LOW : HIGH);
#endif
  if (press.update(digitalRead(kBootButton) == LOW, millis())) {
    Serial.println("approved");
#ifdef BLEND_C3
    digitalWrite(kBlueLed, HIGH);  // light off again
#endif
    return true;
  }
  delay(10);
}
Serial.println("timed out");
#ifdef BLEND_C3
digitalWrite(kBlueLed, HIGH);  // light off again
#endif
return false;

}
