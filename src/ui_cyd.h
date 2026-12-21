#pragma once
#include <stddef.h>
#include <stdint.h>

// The CYD touchscreen (only built for the `cyd` blend). Screens follow the
// "Sigly CYD screens" design: 240x320 portrait, dark ground, lime accent.

void uiBegin(const char* deviceName);  // screen + touch on, shows the device name

// Call after Bluetooth is on (the PIN keypad shuffle and new words need real randomness).
// Shows "Enter PIN" if the seed is locked, or "Set up Sigly" (create 24 words or restore
// them) on the first boot and after a wipe. Once unlocked it calls setSeed() and shows
// "Waiting for your wallet". Until then every key request is refused.
void uiStartLocked();
void uiService();                      // call often from loop(): draws and reads touch

// The approval callback for apdu.cpp on the CYD. Shows what is being signed and waits for
// press-and-hold (approve), Reject, or 30 s (refuse). Returns true = sign.
// Afterwards a receipt stays up until Done, BOOT, 60 s, or the next request.
bool uiApprove(const uint8_t* message, size_t len);
// A Fortress vault request (vault_msg.h), Falcon-signed after you approve. Same press and hold.
bool uiApproveVault(const uint8_t* message, size_t len);
void uiVaultSigned(bool ok);  // the Falcon signature is ready (or failed): open the receipt
void uiFalconTick();          // called while Falcon works: keeps the "Signing" ring turning
// A post-quantum (ML-DSA-44) request: a Solana v2 message that pays from this wallet's own
// post-quantum address (apdu.cpp checked). Shown like a send; anything that isn't a plain
// SOL transfer gets only Reject. The receipt is uiVaultSigned().
bool uiApprovePq(const uint8_t* message, size_t len);

// Called right after signing: puts the signature (the transaction id) on the receipt.
void uiShowSignature(const uint8_t signature[64]);
