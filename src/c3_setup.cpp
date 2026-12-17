#include "c3_setup.h"

#include <stdio.h>
#include <string.h>

#include "bip39.h"

namespace {

void wipeBytes(void* p, size_t n) {
  volatile uint8_t* v = (volatile uint8_t*)p;
  while (n--) *v++ = 0;
}

}  // namespace

void RecoverySetup::reset() {
  wipeBytes(words_, sizeof words_);
  wipeBytes(ask_, sizeof ask_);
  tries_ = 0;
  state_ = State::kIdle;
}

void RecoverySetup::fail(const char* why, bool) {
  char buf[96];
  snprintf(buf, sizeof buf, "SETUP> FAILED %s. Nothing was saved.", why);
  h_.say(buf, h_.ctx);
  reset();
}

void RecoverySetup::tick(uint32_t now) {
  if (state_ == State::kIdle || state_ == State::kDone) return;
  if ((int32_t)(now - startedAt_) > (int32_t)kSetupSessionMs) fail("timed out", false);
  else if (state_ == State::kWaitBoot && (int32_t)(now - bootDeadline_) > 0) fail("BOOT not pressed in time", false);
}

void RecoverySetup::onLine(const char* line, uint32_t now) {
  // Trim leading spaces; compare the first word.
  while (*line == ' ') line++;
  char cmd[16] = {};
  size_t i = 0;
  while (line[i] && line[i] != ' ' && line[i] != '\r' && i < sizeof cmd - 1) { cmd[i] = line[i]; i++; }

  if (!strcmp(cmd, "CANCEL")) {
    if (busy()) fail("cancelled", false);
    return;
  }
  if (!strcmp(cmd, "SETUP")) {
    if (exists_) {
      h_.say("SETUP> ERR this board already has a wallet. Erase it first: hold BOOT 10 s, release, press again.", h_.ctx);
      return;
    }
    if (busy()) return;
    reset();
    state_ = State::kWaitBoot;
    startedAt_ = now;
    bootDeadline_ = now + kSetupBootWaitMs;
    h_.say("SETUP> OK press BOOT on the board within 60 s. The words appear only once.", h_.ctx);
    return;
  }
  if (!strcmp(cmd, "CHECK") && state_ == State::kVerify) {
    // Expect exactly kSetupChecks words after CHECK.
    const char* p = line + i;
    bool ok = true;
    for (int k = 0; k < kSetupChecks; k++) {
      while (*p == ' ') p++;
      char w[16] = {};
      size_t n = 0;
      while (*p && *p != ' ' && *p != '\r' && *p != '\n' && n < sizeof w - 1) w[n++] = *p++;
      if (n == 0 || strcmp(w, bip39Word(words_[ask_[k] - 1])) != 0) ok = false;
    }
    if (ok) {
      uint8_t seed[64];
      bip39ToSeed(words_, "", seed);
      bool saved = h_.save(seed, h_.ctx);
      wipeBytes(seed, sizeof seed);
      reset();
      if (saved) {
        state_ = State::kDone;
        exists_ = true;
        h_.say("SETUP> DONE your wallet is saved. Keep the 24 words safe, they are the only backup.", h_.ctx);
      } else {
        h_.say("SETUP> FAILED could not save the wallet. Start again.", h_.ctx);
      }
      return;
    }
    if (++tries_ >= kSetupMaxTries) {
      fail("3 wrong checks, the words are gone", true);
      return;
    }
    h_.say("SETUP> WRONG check your notes and try again.", h_.ctx);
    ask();
  }
}

void RecoverySetup::ask() {
  char buf[64];
  snprintf(buf, sizeof buf, "SETUP> CHECK %d %d %d : send CHECK <word> <word> <word>",
           ask_[0], ask_[1], ask_[2]);
  h_.say(buf, h_.ctx);
}

void RecoverySetup::onBoot(uint32_t now) {
  if (state_ != State::kWaitBoot) return;
  (void)now;
  uint8_t entropy[kEntropySize];
  h_.randomBytes(entropy, sizeof entropy, h_.ctx);
  bip39FromEntropy(entropy, words_);
  wipeBytes(entropy, sizeof entropy);

  h_.say("SETUP> WORDS", h_.ctx);
  for (int w = 0; w < kWordCount; w++) {
    char buf[40];
    snprintf(buf, sizeof buf, "SETUP> %d %s", w + 1, bip39Word(words_[w]));
    h_.say(buf, h_.ctx);
  }
  h_.say("SETUP> END write the 24 words down in order. They will not be shown again.", h_.ctx);

  // Three different positions, in order, chosen at random.
  uint8_t r[8];
  h_.randomBytes(r, sizeof r, h_.ctx);
  int n = 0;
  for (int k = 0; n < kSetupChecks && k < 8; k++) {
    int pos = 1 + r[k] % kWordCount;
    bool dup = false;
    for (int j = 0; j < n; j++) dup |= ask_[j] == pos;
    if (!dup) ask_[n++] = (uint8_t)pos;
  }
  for (int p = 1; n < kSetupChecks; p++) {  // very unlikely fallback: fill with the lowest free ones
    bool dup = false;
    for (int j = 0; j < n; j++) dup |= ask_[j] == p;
    if (!dup) ask_[n++] = (uint8_t)p;
  }
  // sort ascending so the question reads in order
  for (int a = 0; a < kSetupChecks; a++)
    for (int b = a + 1; b < kSetupChecks; b++)
      if (ask_[b] < ask_[a]) { uint8_t t = ask_[a]; ask_[a] = ask_[b]; ask_[b] = t; }
  state_ = State::kVerify;
  tries_ = 0;
  ask();
}
