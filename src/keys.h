#pragma once
#include <stddef.h>
#include <stdint.h>

// Solana keys, the same way every Solana wallet makes them:
//
//   seed (64 bytes) --SLIP-10--> private key for a path like 44'/501'/0'/0'
//   private key     --Ed25519--> public key = the Solana address
//
// The seed comes from setSeed(): random bytes saved in flash on the board (seed_store.cpp),
// or the public test phrase "abandon ... about" in the unit tests.

void setSeed(const uint8_t seed[64]);
bool hasSeed();
void clearSeed();  // locking: wipes the seed from RAM, every key request is refused again

// path: e.g. {44, 501, 0, 0}. Every level is "hardened" (the ' in 44'), as Solana requires.
void deriveKey(const uint32_t* path, size_t pathLen, uint8_t privateKey[32]);

void publicKeyFromPrivate(const uint8_t privateKey[32], uint8_t publicKey[32]);

// The first account's address as text (44'/501'/0'/0', the one Phantom shows first). out holds
// 45 bytes. False when locked. Public, so it is safe to print.
bool mainAccountAddress(char out[45]);

// Ed25519 signature over message (for Solana: the serialized transaction message).
void signMessage(const uint8_t privateKey[32], const uint8_t* message, size_t len,
                 uint8_t signature[64]);

// The wallet's Falcon-512 key pair (quantum-safe), grown from the same seed. False when
// locked. Needs ~20 KB of stack: on the board, call it through falcon_sign.h.
bool deriveFalconKeys(uint8_t publicKey[897], uint8_t secretKey[1281]);

// Overwrites secret bytes with zeros so they don't linger in RAM.
void wipe(void* secret, size_t len);
