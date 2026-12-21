#include "curve_check.h"

#include <string.h>

// Numbers mod p = 2^255 - 19, as 16 pieces of 16 bits (TweetNaCl's "gf").
typedef int64_t gf[16];

static const gf kOne = {1};
static const gf kD = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
                      0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
static const gf kSqrtM1 = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
                           0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};

static void carry(gf o) {
  for (int i = 0; i < 16; i++) {
    o[i] += (int64_t)1 << 16;
    int64_t c = o[i] >> 16;
    o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
    o[i] -= c << 16;
  }
}

static void select(gf p, gf q, int b) {
  int64_t c = ~(int64_t)(b - 1);
  for (int i = 0; i < 16; i++) {
    int64_t t = c & (p[i] ^ q[i]);
    p[i] ^= t;
    q[i] ^= t;
  }
}

static void pack(uint8_t o[32], const gf n) {
  gf m, t;
  memcpy(t, n, sizeof t);
  carry(t);
  carry(t);
  carry(t);
  for (int j = 0; j < 2; j++) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; i++) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    int b = (int)((m[15] >> 16) & 1);
    m[14] &= 0xffff;
    select(t, m, 1 - b);
  }
  for (int i = 0; i < 16; i++) {
    o[2 * i] = (uint8_t)(t[i] & 0xff);
    o[2 * i + 1] = (uint8_t)(t[i] >> 8);
  }
}

static bool differ(const gf a, const gf b) {
  uint8_t c[32], d[32];
  pack(c, a);
  pack(d, b);
  return memcmp(c, d, 32) != 0;
}

static void unpack(gf o, const uint8_t n[32]) {
  for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
  o[15] &= 0x7fff;
}

static void add(gf o, const gf a, const gf b) {
  for (int i = 0; i < 16; i++) o[i] = a[i] + b[i];
}
static void sub(gf o, const gf a, const gf b) {
  for (int i = 0; i < 16; i++) o[i] = a[i] - b[i];
}
static void mul(gf o, const gf a, const gf b) {
  int64_t t[31] = {0};
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
  for (int i = 0; i < 16; i++) o[i] = t[i];
  carry(o);
  carry(o);
}
static void square(gf o, const gf a) { mul(o, a, a); }

// i^((p-5)/8), the step of the square root.
static void pow2523(gf o, const gf i) {
  gf c;
  memcpy(c, i, sizeof c);
  for (int a = 250; a >= 0; a--) {
    square(c, c);
    if (a != 1) mul(c, c, i);
  }
  memcpy(o, c, sizeof c);
}

bool onEd25519Curve(const uint8_t point[32]) {
  gf y, num, den, den2, den4, den6, t, x, chk;
  unpack(y, point);
  square(num, y);       // y^2
  mul(den, num, kD);    // d*y^2
  sub(num, num, kOne);  // u = y^2 - 1
  add(den, kOne, den);  // v = d*y^2 + 1

  // x = u * v^3 * (u * v^7)^((p-5)/8): the candidate root (RFC 8032 5.1.3).
  square(den2, den);
  square(den4, den2);
  mul(den6, den4, den2);
  mul(t, den6, num);
  mul(t, t, den);
  pow2523(t, t);
  mul(t, t, num);
  mul(t, t, den);
  mul(t, t, den);
  mul(x, t, den);

  square(chk, x);
  mul(chk, chk, den);
  if (differ(chk, num)) mul(x, x, kSqrtM1);  // the other root candidate
  square(chk, x);
  mul(chk, chk, den);
  return !differ(chk, num);  // v*x^2 == u: a root exists, the point is on the curve
}
