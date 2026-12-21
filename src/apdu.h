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
