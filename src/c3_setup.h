#pragma once
#include <stddef.h>
#include <stdint.h>

// First-time setup of a screenless C3: make 24 recovery words, show them ONCE over the USB
// cable, make you prove you wrote them down, and only then save the wallet.
//
// How it talks: plain text lines on the USB serial port. Lines from the board start with
// "SETUP> " so a program can pick them out of the normal log. Lines to the board:
//   SETUP               start (only a board with no wallet agrees)
//   (press BOOT)        within 60 s: the board shows the words
//   CHECK w5 w11 w20    three of your words, asked for by the board, to prove you wrote them
//   CANCEL              stop; nothing is saved
// Words are shown once and kept only in RAM until the check passes. Three wrong checks, a
// timeout or CANCEL wipe them and nothing is saved.
//
// No Arduino code in here, so the unit tests run it on your computer: pio test -e native

constexpr uint32_t kSetupBootWaitMs = 60000;   // time to press BOOT after SETUP
constexpr uint32_t kSetupSessionMs = 300000;   // the whole thing: 5 minutes
constexpr int kSetupChecks = 3;                // words asked back
constexpr int kSetupMaxTries = 3;

struct SetupHooks {
  void (*say)(const char* line, void* ctx);                  // send one line to the computer
  void (*randomBytes)(uint8_t* out, size_t len, void* ctx);  // real random numbers
  bool (*save)(const uint8_t seed[64], void* ctx);           // keep the wallet; true = saved
  void* ctx;
};

class RecoverySetup {
 public:
  RecoverySetup(const SetupHooks& hooks, bool walletExists) : h_(hooks), exists_(walletExists) {}

  void onLine(const char* line, uint32_t now);
  // A fresh BOOT press (not a button that was already held).
  void onBoot(uint32_t now);
  // Call every loop: handles the timeouts.
  void tick(uint32_t now);

  // The wallet was erased (5 wrong passphrases): a new setup is allowed again, no restart needed.
  void setWalletExists(bool exists) { exists_ = exists; }

  bool busy() const { return state_ == State::kWaitBoot || state_ == State::kVerify; }
  bool done() const { return state_ == State::kDone; }

 private:
  enum class State { kIdle, kWaitBoot, kVerify, kDone };
  void reset();                       // wipes the words, back to idle
  void ask();                         // picks the positions and prints the question
  void fail(const char* why, bool counts);

  SetupHooks h_;
  bool exists_;
  State state_ = State::kIdle;
  uint32_t startedAt_ = 0, bootDeadline_ = 0;
  uint16_t words_[24] = {};
  uint8_t ask_[kSetupChecks] = {};  // 1-based word positions
  int tries_ = 0;
};
