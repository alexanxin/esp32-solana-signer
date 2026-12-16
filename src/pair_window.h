#pragma once
#include <stdint.h>

// The BOOT button rules for the screenless C3: one button both approves a signature (a
// short press) and lets a new phone pair (a long hold), and neither may count as the other.
//
// No Arduino code in here, so the unit tests run it on your computer: pio test -e native

constexpr uint32_t kPairHoldMs = 3000;     // hold BOOT this long to allow a new phone
constexpr uint32_t kPairWindowMs = 60000;  // ...which then has this long to pair
constexpr uint32_t kReleaseMs = 50;        // "up" this long is a real release, not a bounce

// A press that counts only if the button was up first, so a button that is already held
// (for pairing) never approves a signature.
class FreshPress {
 public:
  // Call every few ms with the button's state. True = a new press is down.
  bool update(bool down, uint32_t now);

 private:
  bool up_ = false;
  bool armed_ = false;
  uint32_t upSince_ = 0;
};

constexpr uint32_t kResetHoldMs = 10000;     // hold BOOT this long to ask for a reset
constexpr uint32_t kResetConfirmMs = 10000;  // ...then release and press again within this

// Factory reset: a long hold arms it, a new press confirms. A stuck button or one long
// lean on the board never erases the key by itself.
class ResetGesture {
 public:
  // Call from loop() with the button's state. True = erase now.
  bool update(bool down, uint32_t now);
  // Call after anything that stopped update() for a while, as with PairWindow. Cancels.
  void resync(bool down);
  bool isArmed(uint32_t now) const;

 private:
  bool ready_ = false;  // the button was seen up since the last hold
  bool holding_ = false;
  bool armed_ = false;
  uint32_t holdStart_ = 0;
  uint32_t armedAt_ = 0;
  FreshPress confirm_;
};

// Holding BOOT opens a short window in which a new phone may pair.
class PairWindow {
 public:
  // Call from loop() with the button's state. True = this hold just opened the window.
  bool update(bool down, uint32_t now);
  // Call after anything that stopped update() for a while (waiting for an approval): a
  // press that is down now doesn't count until it has been released.
  void resync(bool down);
  bool isOpen(uint32_t now) const;
  void close();

 private:
  bool armed_ = false;  // the button was seen up since the last hold
  bool holding_ = false;
  bool open_ = false;
  uint32_t holdStart_ = 0;
  uint32_t openedAt_ = 0;
};
