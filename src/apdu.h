#pragma once
#include <stddef.h>
#include <stdint.h>

// An APDU command is: [CLA][INS][P1][P2][Lc][data: Lc bytes]
// A response is:      [data...][SW1][SW2]   where 0x9000 means "OK".
//
// Commands the probe answers:
//   B0 01  get app and version  (OS level: "which app is open?")  -> TODO(human)
//   E0 04  Solana: get app configuration
//   E0 05  Solana: get public key for a derivation path
//   E0 06  Solana: sign transaction        -> asks the human, then signs
//   E0 07  Solana: sign off-chain message  -> asks the human, then signs
//   E0 40  Fortress: the wallet's Falcon-512 public key (897 bytes)
//   E0 41  Fortress: Falcon-sign a vault request (vault_msg.h) -> asks the human, then signs
//          (666 bytes). Our own commands: the Ledger Solana app has nothing at 0x40/0x41.
//   E0 42  Post-quantum: the wallet's ML-DSA-44 key -> public key (1312) | bump | address (32)
//   E0 43  Post-quantum: sign a Solana v2 message (mldsa_sign.h) -> asks the human, then
//          returns the 3,734-byte typed signature 0x01 | bump | public key | signature.
//          The message comes in parts like E0 06: P2 0x02 = more parts follow, 0x01 = a
//          later part. No path: the key is the slot's own (mldsa_sign.h says which).
// Anything else is logged and answered "unknown instruction" (0x6D00), so the serial
// log tells us exactly which extra commands a wallet expects.

// ---- The C3's lock (lock_state.h) ----
// Optional. Without hooks (the CYD, the tests) nothing below changes. With hooks:
//   locked   -> every command answers 0x5515, like a locked Ledger ("unlock your device"),
//               even B0 01, except E0 50 (unlock), E0 51 (lock) and E0 52 (status);
//   unlocked -> as usual, and E0 51 locks again;
//   no wallet yet -> as usual (isLocked is false, key requests get 0x6985).
//   E0 50 00 00 Lc <passphrase>   unlock. 9000 ok | 6982 wrong, data = tries left |
//                                 6a88 wiped, no wallet left | 6a84 no memory | 6a80 not allowed
//   E0 51 00 00 00                lock now
//   E0 52 00 00 00                status: [locked 1/0][tries left]
//   E0 53 00 00 00                auto-lock time: [minutes] (1, 2, 5 or 10). Only while unlocked.
//   E0 53 00 00 01 <minutes>      set it (1, 2, 5 or 10; kept after a restart) -> [minutes] 9000;
//                                 6a80 not on the list; 6f00 could not be saved
struct LockHooks {
  bool (*isLocked)();
  // 0 ok, 1 wrong passphrase, 2 wiped (last try), 3 no memory, 4 no vault
  int (*unlock)(const char* passphrase, size_t len);
  void (*lockNow)();
  void (*used)();      // a signature was made: restart the idle timer
  int (*triesLeft)();
  int (*autoLockMinutes)();           // the current choice: 1, 2, 5 or 10
  bool (*setAutoLockMinutes)(uint8_t minutes);  // false = could not be saved
};
void setLockHooks(const LockHooks* hooks);  // nullptr = no lock feature

size_t handleApdu(const uint8_t* apdu, size_t len, uint8_t* out, size_t outCap);

// How big `out` must be for this command. Most answers fit 900 bytes; the post-quantum ones
// need ~3.7 KB, so the caller takes that from the heap only when it is needed.
size_t apduResponseCapacity(const uint8_t* apdu, size_t len);

// Who decides whether to sign. main.cpp plugs in the BOOT button (approve.cpp);
// the unit tests plug in a fake that always says yes or no.
// Returns true = sign, false = refuse. Without a callback, everything is refused.
typedef bool (*ApprovalFn)(const uint8_t* message, size_t len);
void setApprovalCallback(ApprovalFn fn);

// Who decides whether to Falcon-sign a vault request (E0 41). Separate from the one above so
// the screen can say "Vault spend" instead of decoding it as a Solana transaction.
// Without a callback, every vault request is refused.
void setVaultApprovalCallback(ApprovalFn fn);

// Told when an approved vault request is done: true = Falcon signature made. Optional.
typedef void (*VaultSignedFn)(bool ok);
void setVaultSignedCallback(VaultSignedFn fn);

// Who decides whether to sign a post-quantum (v2) message. Called only after Sigly checked
// that the message pays from this wallet's own post-quantum address. Without one: refused.
void setPqApprovalCallback(ApprovalFn fn);
// Told when an approved post-quantum signature is done (or failed). Optional.
void setPqSignedCallback(VaultSignedFn fn);

// Told about every signature right after it is made (the CYD shows it on the receipt).
// Optional. A Solana transaction's id is its first signature, in base58.
typedef void (*SignedFn)(const uint8_t signature[64]);
void setSignedCallback(SignedFn fn);

// Exposed so it can be unit-tested.
size_t buildAppAndVersion(uint8_t* out, size_t outCap);
