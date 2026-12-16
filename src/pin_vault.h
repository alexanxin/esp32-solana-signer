#pragma once
#include <stddef.h>
#include <stdint.h>

// The "vault": the 64-byte seed, locked with a key that only the PIN can recreate.
//
//   PIN + salt  --Argon2id (slow on purpose)-->  32-byte key
//   key + seed  --XChaCha20-Poly1305-->          encrypted seed + 16-byte seal (MAC)
//
// The PIN itself is never stored anywhere. A wrong PIN gives a wrong key, the seal check
// fails, and that is how we know the PIN was wrong.
//
// Layout of the 123 bytes saved in flash (the "recipe is written on the box", so the
// Argon2 settings can change later without breaking vaults made earlier):
//
//   [0]       version (1)
//   [1]       Argon2 memory in KB (= blocks)
//   [2]       Argon2 passes
//   [3..18]   salt   (16 random bytes: two boards with the same PIN get different keys)
//   [19..42]  nonce  (24 random bytes: never lock twice with the same key + nonce)
//   [43..58]  MAC    (the tamper seal)
//   [59..122] encrypted seed
//
// No Arduino code in here, so the unit tests run it on your computer: pio test -e native

constexpr size_t kVaultSize = 123;
constexpr size_t kVaultRandomSize = 40;  // salt + nonce
constexpr size_t kPinMin = 4;     // shortest PIN that can still unlock (older vaults, passphrases)
constexpr size_t kNewPinMin = 6;  // shortest PIN you can choose today
// Up to 64 so a passphrase of six recovery-style words with spaces (at most 53) still fits.
constexpr size_t kPinMax = 64;

// Locks `seed` with `pin` (see pinAllowed).
// `random40` must be fresh random bytes (esp_fill_random on the board).
// Returns false if the PIN is not allowed or memory ran out.
bool vaultSeal(const uint8_t seed[64], const char* pin, const uint8_t random40[kVaultRandomSize],
               uint8_t vault[kVaultSize]);

// Opens the vault. true = right PIN, `seed` is filled in.
// false = wrong PIN, tampered vault, or no memory; `seed` is all zeros then.
bool vaultOpen(const uint8_t vault[kVaultSize], const char* pin, uint8_t seed[64]);

// ---- Several wallets, one per PIN ("slots") ----
// Sigly keeps kSlots vaults. Every slot not set up holds a decoy: random bytes with the same
// header as a real vault, so nobody reading the flash can tell how many wallets exist.

constexpr int kSlots = 3;

// Fills `vault` with a decoy. `random120` must be fresh random bytes (kVaultSize - 3).
void vaultDecoy(const uint8_t random120[kVaultSize - 3], uint8_t vault[kVaultSize]);

// Tries `pin` on EVERY slot, even after one opens, so the time it takes never tells
// which slot (or whether any) matched. Returns the slot number 0..n-1 and fills `seed`,
// or -1 (wrong PIN, or no memory) with `seed` all zeros.
int vaultOpenAny(const uint8_t vaults[][kVaultSize], int n, const char* pin, uint8_t seed[64]);

// True if this vault was locked with older (different) Argon2 settings than this firmware
// uses. After a successful unlock the board locks it again with the current ones.
bool vaultNeedsUpgrade(const uint8_t vault[kVaultSize]);

// How much memory vaultOpen() borrows for this vault, in bytes.
size_t vaultWorkBytes(const uint8_t vault[kVaultSize]);

// For a PIN being chosen now: pinAllowed() and at least kNewPinMin characters. Never use it
// to unlock, or a Sigly with a 4 or 5 character PIN would be locked out.
bool newPinAllowed(const char* pin);

// kPinMin..kPinMax characters, each one a key on Sigly's keyboard: letters, digits, space
// and the ASCII symbols (0x20..0x7E). Old Sigly PINs were digits only; those still pass, and
// Argon2 gets the very same bytes, so vaults locked with them open exactly as before.
bool pinAllowed(const char* pin);
