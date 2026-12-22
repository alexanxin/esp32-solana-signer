#include "sha256.h"

#include <string.h>

// FIPS 180-4. Each 64-byte block gets stirred into 8 running numbers (the "state") with
// 64 rounds of shifts, ANDs and additions; the final state is the hash.
namespace {
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void compress(uint32_t st[8], const uint8_t b[64]) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) {
    w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
  }
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = st[0], b2 = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = h + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b2) ^ (a & c) ^ (b2 & c));
    h = g; g = f; f = e; e = d + t1; d = c; c = b2; b2 = a; a = t1 + t2;
  }
  st[0] += a; st[1] += b2; st[2] += c; st[3] += d; st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}
}  // namespace

void sha256Init(Sha256* s) {
  static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  memcpy(s->state, init, sizeof init);
  s->bitLen = 0;
  s->used = 0;
}

void sha256Update(Sha256* s, const void* data, size_t len) {
  const uint8_t* p = (const uint8_t*)data;
  s->bitLen += (uint64_t)len * 8;
  while (len > 0) {
    size_t n = 64 - s->used;
    if (n > len) n = len;
    memcpy(s->block + s->used, p, n);
    s->used += n;
    p += n;
    len -= n;
    if (s->used == 64) {
      compress(s->state, s->block);
      s->used = 0;
    }
  }
}

void sha256Final(Sha256* s, uint8_t out[32]) {
  uint64_t bits = s->bitLen;
  uint8_t pad = 0x80;
  sha256Update(s, &pad, 1);  // a single 1 bit, then zeros up to 8 bytes before a block end
  uint8_t zero = 0;
  while (s->used != 56) sha256Update(s, &zero, 1);
  uint8_t lenBytes[8];
  for (int i = 0; i < 8; i++) lenBytes[i] = (uint8_t)(bits >> (56 - 8 * i));
  sha256Update(s, lenBytes, 8);
  for (int i = 0; i < 8; i++) {
    out[4 * i] = s->state[i] >> 24;
    out[4 * i + 1] = s->state[i] >> 16;
    out[4 * i + 2] = s->state[i] >> 8;
    out[4 * i + 3] = s->state[i];
  }
}

void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* data, size_t dataLen,
                uint8_t out[32]) {
  uint8_t k[64] = {0};
  Sha256 h;
  if (keyLen > 64) {  // a long key is hashed first
    sha256Init(&h);
    sha256Update(&h, key, keyLen);
    sha256Final(&h, k);
  } else {
    for (size_t i = 0; i < keyLen; i++) k[i] = key[i];
  }
  uint8_t pad[64], inner[32];
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
  sha256Init(&h);
  sha256Update(&h, pad, 64);
  sha256Update(&h, data, dataLen);
  sha256Final(&h, inner);
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
  sha256Init(&h);
  sha256Update(&h, pad, 64);
  sha256Update(&h, inner, 32);
  sha256Final(&h, out);
  // The key may be secret (the HKDF's PRK is): clear the copies.
  volatile uint8_t* v = k;
  for (int i = 0; i < 64; i++) v[i] = 0;
  v = pad;
  for (int i = 0; i < 64; i++) v[i] = 0;
  v = inner;
  for (int i = 0; i < 32; i++) v[i] = 0;
}
