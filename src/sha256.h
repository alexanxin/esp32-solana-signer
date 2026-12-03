#pragma once
#include <stddef.h>
#include <stdint.h>

// SHA-256, the hash Solana uses to work out "derived" addresses (see tx_decode.cpp).
// Small and plain so the same code runs on the board and in the host tests.
struct Sha256 {
  uint32_t state[8];
  uint64_t bitLen;
  uint8_t block[64];
  size_t used;
};

void sha256Init(Sha256* s);
void sha256Update(Sha256* s, const void* data, size_t len);
void sha256Final(Sha256* s, uint8_t out[32]);
