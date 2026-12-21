#pragma once
#include <stddef.h>
#include <stdint.h>

// ML-DSA-44: the post-quantum signature Solana's typed signers use (SIMD-0759, draft).
// An extra on top of Ed25519 and Falcon; nothing existing changes.
//
// The key comes from the unlocked wallet's seed, so the 24 recovery words (and the
// passphrase, if the slot has one) bring it back. No second backup:
//
//   seed32 = SLIP-10 Ed25519 key at m/44'/501'/0'/0'/759' of the slot's 64-byte BIP39 seed
//   xi     = sha256("solana-ml-dsa-44-key-derive-v1" || seed32)        (SIMD-0759)
//   pk, sk = ML-DSA.KeyGen_internal(xi)                                (FIPS 204)
//
// Why that path: SIMD-0759 takes a 32-byte seed but does not say where a wallet gets it.
// A path of its own (759 = the SIMD number) keeps it apart from the normal Solana key at
// 44'/501'/0'/0', so a key exported from Phantom never gives the post-quantum key away,
// and any tool that knows SLIP-10 can rebuild it from the words.
//
// Address = sha256("typed-signer" || 0x01 || sha256(pk) || bump || 32 zero bytes ||
// "ProgramDerivedAddress"), bump from 255 down, first one off the Ed25519 curve.
// Signature: FIPS 204 with the 32-byte address as context, over the whole v2 message.
//
// The key is made again for every request and wiped right after: it never stays in RAM,
// and a locked Sigly (no seed) can't make it at all.

constexpr size_t kMlDsaPublicKeySize = 1312;
constexpr size_t kMlDsaSecretKeySize = 2560;
constexpr size_t kMlDsaSignatureSize = 2420;
// What goes into the transaction for one ML-DSA signer: 0x01 | bump | public key | signature.
constexpr size_t kTypedSignatureSize = 2 + kMlDsaPublicKeySize + kMlDsaSignatureSize;  // 3734
constexpr uint32_t kMlDsaPathIndex = 759;

// --- Plain steps (unit-tested on the computer) ---

// seed32 from the unlocked wallet. False when locked.
bool mldsaWalletSeed(uint8_t seed32[32]);
void mldsaXi(const uint8_t seed32[32], uint8_t xi[32]);
bool mldsaKeyPair(const uint8_t seed32[32], uint8_t publicKey[kMlDsaPublicKeySize],
                  uint8_t secretKey[kMlDsaSecretKeySize]);
// False only if no bump works (never happens in practice).
bool typedSignerAddress(const uint8_t publicKey[kMlDsaPublicKeySize], uint8_t address[32],
                        uint8_t* bump);
bool mldsaSignWithContext(const uint8_t secretKey[kMlDsaSecretKeySize], const uint8_t* message,
                          size_t len, const uint8_t context[32],
                          uint8_t signature[kMlDsaSignatureSize]);
bool mldsaVerifyWithContext(const uint8_t publicKey[kMlDsaPublicKeySize], const uint8_t* message,
                            size_t len, const uint8_t context[32],
                            const uint8_t signature[kMlDsaSignatureSize]);

// --- The wallet's own key (on the board: in a helper task with a big stack) ---

// Public key, address and bump of the unlocked wallet. False when locked.
bool mldsaWalletPublicKey(uint8_t publicKey[kMlDsaPublicKeySize], uint8_t address[32],
                          uint8_t* bump);
// Signs a v2 message and writes the 3,734-byte typed signature (0x01 | bump | pk | sig).
bool mldsaWalletSign(const uint8_t* message, size_t len, uint8_t typedSignature[kTypedSignatureSize]);

// Numbers from the last wallet call, for the serial log and the hardware test.
struct MlDsaStats {
  uint32_t keygenMs;
  uint32_t signMs;       // 0 for a public key request
  uint32_t stackUnused;  // bytes of the helper task's stack never touched
  uint32_t heapFree;     // free heap right after
  uint32_t heapMin;      // lowest free heap since start
};
const MlDsaStats& mldsaLastStats();

// Called about every 10 ms while the board works, from the task that asked (the CYD spins
// its ring with it). Optional.
void setMlDsaWaitHook(void (*hook)());
