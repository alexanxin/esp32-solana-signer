#pragma once
#include <stddef.h>
#include <stdint.h>

// The C3's lock, the part that has no Arduino code in it (so the tests run on a computer).
//
// Think of a hotel safe. The seed lives in a locked box (the PIN vault, pin_vault.h). You open
// it once with your passphrase; the wallet apps then use it as usual; and it closes again
// by itself. This file holds the rules for "by itself" and for what counts as a secret.

// How long the board stays unlocked after its last real use (an unlock or a signature).
// Polling does not count: a wallet app asks "are you there?" every 5 seconds forever.
// Power loss always locks it, because the seed only lives in RAM while unlocked.
// You choose 1, 2, 5 or 10 minutes (like a Ledger), no "off". The choice is kept in flash.
constexpr uint8_t kC3AutoLockDefaultMin = 5;
constexpr uint8_t kC3AutoLockChoices[] = {1, 2, 5, 10};
bool autoLockMinutesAllowed(uint8_t minutes);
// Minutes as stored (0 = never chosen, or anything not on the list) -> milliseconds.
uint32_t autoLockMs(uint8_t storedMinutes);

// The C3 has no screen to show a hint on and a thief can try offline, so the passphrase
// has to be longer than the CYD's 6-character PIN. 5 wrong tries wipe the board (the 24
// words bring the wallet back).
constexpr size_t kC3PassphraseMin = 8;
constexpr int kC3MaxTries = 5;

// Letters, digits, space and ASCII symbols, 8..64 characters (pin_vault.h's pinAllowed plus
// the longer minimum).
bool c3PassphraseAllowed(const char* passphrase);

// The commands that carry a passphrase. Their bytes must never reach the log.
// apdu = [CLA][INS]...; true for the unlock command (E0 50).
bool isSecretApdu(const uint8_t* apdu, size_t len);

// Counts down from the last use. Plain millis() values; unsigned subtraction keeps it right
// when the counter wraps (after about 49 days).
class AutoLock {
 public:
  explicit AutoLock(uint32_t idleMs = (uint32_t)kC3AutoLockDefaultMin * 60000UL) : idleMs_(idleMs) {}
  void setIdleMs(uint32_t idleMs) { idleMs_ = idleMs; }
  void open(uint32_t now) { open_ = true; last_ = now; }  // unlocked just now
  void used(uint32_t now) { if (open_) last_ = now; }      // a signature
  void close() { open_ = false; }
  bool isOpen() const { return open_; }
  // True once, when it is time to lock: the caller wipes the seed, then calls close().
  bool due(uint32_t now) const { return open_ && (uint32_t)(now - last_) >= idleMs_; }

 private:
  uint32_t idleMs_;
  uint32_t last_ = 0;
  bool open_ = false;
};
