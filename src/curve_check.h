#pragma once
#include <stdint.h>

// Is these 32 bytes a point on the Ed25519 curve?
//
// Solana's "program derived addresses" must NOT be on the curve: then no private key can
// exist for them. The post-quantum (ML-DSA-44) address is made the same way (SIMD-0759):
// hash with bump 255, 254, ... until the hash is off the curve. The board works out its own
// address with this, so the address on screen never comes from the phone.
//
// Same test as Solana (curve25519-dalek decompress): read y (top bit = sign of x), and the
// point exists if x^2 = (y^2 - 1) / (d*y^2 + 1) has a square root mod 2^255 - 19.
// Field maths after TweetNaCl (public domain). Not constant time: addresses are public.
bool onEd25519Curve(const uint8_t point[32]);
