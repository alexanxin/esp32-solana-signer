#pragma once
#include <stddef.h>
#include <stdint.h>

// Falcon-512: the quantum-safe signature the Fortress vault asks for on every spend.
//
// Think of Ed25519 (the normal Solana signature) as a padlock that a future quantum computer
// could pick. Falcon is a second, different lock that quantum computers can't pick. The
// vault only opens when both are signed.
//
// The Falcon key is grown from the same 64-byte seed as the Solana keys, so the 24 recovery
// words bring it back too. No second backup.
//
// Memory: signing needs about 45 KB of stack, more than the normal Arduino task has. On the
// board, call these from a task created with a big enough stack.

constexpr size_t kFalconPublicKeySize = 897;
constexpr size_t kFalconSecretKeySize = 1281;
constexpr size_t kFalconSignatureSize = 666;  // what the vault takes: padded with zeros

// Same seed in, same key pair out.
bool falconKeyFromSeed(const uint8_t seed[64], uint8_t publicKey[kFalconPublicKeySize],
                       uint8_t secretKey[kFalconSecretKeySize]);

// Signs message. signature is always 666 bytes (zeros at the end); usedLen, if given, says
// how many of them are the real signature.
bool falconSign(const uint8_t secretKey[kFalconSecretKeySize], const uint8_t* message,
                size_t len, uint8_t signature[kFalconSignatureSize], size_t* usedLen = nullptr);

// Checks a signature (usedLen bytes of it). For tests and self-checks; the vault checks on-chain.
bool falconVerify(const uint8_t publicKey[kFalconPublicKeySize], const uint8_t* message,
                  size_t len, const uint8_t* signature, size_t usedLen);

// The wallet's own Falcon key (from the unlocked seed; false when locked). On the board the
// work runs in a helper task with a 56 KB stack, and these wait for it (~2 s to sign: the key
// is grown again each time, so it never sits in memory between requests).
bool falconWalletPublicKey(uint8_t publicKey[kFalconPublicKeySize]);
bool falconWalletSign(const uint8_t* message, size_t len, uint8_t signature[kFalconSignatureSize]);

// Called about every 10 ms while the board does Falcon maths (key ~1.7 s, signature ~0.4 s),
// from the same task that asked. The CYD uses it to spin the ring. Optional.
void setFalconWaitHook(void (*hook)());

#ifdef FALCON_SELFTEST
// Board check, only in builds with -D FALCON_SELFTEST: makes a throwaway key from a test seed,
// signs and checks once in a task with a big stack, and prints the times and stack left.
void falconSelfTest();
#endif
