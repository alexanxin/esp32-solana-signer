#pragma once
#include <stddef.h>
#include <stdint.h>

// What the Fortress vault asks Sigly to sign with Falcon. Every request is 94 bytes:
//
//   tag (14 letters) | vault (32) | to (32) | lamports (8) | counter (8)
//
// The tag says what it is, so the screen can say it in words. The counter goes up by one on
// every action, so an old signature can never be used twice. Sigly's Falcon key signs these
// and nothing else: anything that isn't exactly this shape is refused.

constexpr size_t kVaultMessageSize = 94;

struct VaultRequest {
  enum Kind { kSpend, kStopRescue, kNewRescueKey, kClose, kCancel, kAddCanary, kLinkBackup };
  Kind kind;
  uint8_t vault[32];
  uint8_t to[32];     // spend: who gets the SOL; close: who gets the deposit back;
                      // new key: the new paper key's fingerprint; stop: the vault again;
                      // cancel: where the waiting withdrawal was going; canary: its fingerprint;
                      // link: the backup vault that rescue will send to
  uint64_t lamports;  // spend, and cancel (the amount that stops waiting). 1 SOL = 1,000,000,000
  uint64_t counter;
};

bool parseVaultMessage(const uint8_t* message, size_t len, VaultRequest* out);
