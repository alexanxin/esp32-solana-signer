#!/usr/bin/env python3
"""ML-DSA-44 signature verification (FIPS 204, Algorithm 3 / 8) in plain Python.

Standard library only (hashlib SHAKE). Written to be read and checked: no speed tricks.
Verification only; it holds no secret and cannot sign.

    python3 mldsa44_verify.py PUBKEY_FILE MESSAGE_FILE SIGNATURE_FILE [CONTEXT_FILE]
"""
import hashlib
import sys

Q = 8380417
D = 13
TAU = 39
GAMMA1 = 1 << 17
GAMMA2 = (Q - 1) // 88  # 95232
K, L = 4, 4
OMEGA = 80
BETA = 78  # tau * eta, eta = 2
C_TILDE = 32  # lambda / 4, lambda = 128
PK_LEN, SIG_LEN = 1312, 2420


def shake128(data, n):
    return hashlib.shake_128(data).digest(n)


def shake256(data, n):
    return hashlib.shake_256(data).digest(n)


def _brv8(x):
    return int(format(x, "08b")[::-1], 2)


ZETAS = [pow(1753, _brv8(k), Q) for k in range(256)]
N_INV = pow(256, -1, Q)


def ntt(a):
    w = list(a)
    m, ln = 0, 128
    while ln >= 1:
        for start in range(0, 256, 2 * ln):
            m += 1
            z = ZETAS[m]
            for j in range(start, start + ln):
                t = z * w[j + ln] % Q
                w[j + ln] = (w[j] - t) % Q
                w[j] = (w[j] + t) % Q
        ln //= 2
    return w


def inv_ntt(a):
    w = list(a)
    m, ln = 256, 1
    while ln < 256:
        for start in range(0, 256, 2 * ln):
            m -= 1
            z = -ZETAS[m]
            for j in range(start, start + ln):
                t = w[j]
                w[j] = (t + w[j + ln]) % Q
                w[j + ln] = (t - w[j + ln]) % Q
                w[j + ln] = z * w[j + ln] % Q
        ln *= 2
    return [x * N_INV % Q for x in w]


def unpack_bits(data, bits, count):
    """Little-endian bit stream -> `count` unsigned values of `bits` bits."""
    acc = int.from_bytes(data, "little")
    mask = (1 << bits) - 1
    return [(acc >> (bits * i)) & mask for i in range(count)]


def expand_a(rho):
    A = []
    for r in range(K):
        row = []
        for s in range(L):
            stream = hashlib.shake_128(rho + bytes([s, r]))
            buf, off, coeffs = stream.digest(1680), 0, []
            while len(coeffs) < 256:
                if off + 3 > len(buf):
                    buf = stream.digest(len(buf) * 2)
                v = (buf[off] | buf[off + 1] << 8 | (buf[off + 2] & 0x7F) << 16)
                off += 3
                if v < Q:
                    coeffs.append(v)
            row.append(coeffs)  # already "in the NTT domain" by definition
        A.append(row)
    return A


def sample_in_ball(seed):
    buf = shake256(seed, 8 + 1024)
    signs = int.from_bytes(buf[:8], "little")
    pos = 8
    c = [0] * 256
    for i in range(256 - TAU, 256):
        while True:
            j = buf[pos]
            pos += 1
            if j <= i:
                break
        c[i] = c[j]
        c[j] = 1 - 2 * (signs & 1)
        signs >>= 1
    return c


def decompose(r):
    r %= Q
    r0 = r % (2 * GAMMA2)
    if r0 > GAMMA2:
        r0 -= 2 * GAMMA2
    if r - r0 == Q - 1:
        return 0, r0 - 1
    return (r - r0) // (2 * GAMMA2), r0


def use_hint(h, r):
    m = (Q - 1) // (2 * GAMMA2)  # 44
    r1, r0 = decompose(r)
    if h == 0:
        return r1
    return (r1 + 1) % m if r0 > 0 else (r1 - 1) % m


def decode_pk(pk):
    rho = pk[:32]
    t1 = [unpack_bits(pk[32 + 320 * i: 32 + 320 * (i + 1)], 10, 256) for i in range(K)]
    return rho, t1


def decode_sig(sig):
    c_tilde = sig[:C_TILDE]
    zs = []
    for i in range(L):
        chunk = sig[C_TILDE + 576 * i: C_TILDE + 576 * (i + 1)]
        zs.append([GAMMA1 - v for v in unpack_bits(chunk, 18, 256)])
    y = sig[C_TILDE + 576 * L:]
    h = [[0] * 256 for _ in range(K)]
    index = 0
    for i in range(K):
        end = y[OMEGA + i]
        if end < index or end > OMEGA:
            return None
        first = index
        while index < end:
            if index > first and y[index - 1] >= y[index]:
                return None
            h[i][y[index]] = 1
            index += 1
    if any(y[i] for i in range(index, OMEGA)):
        return None
    return c_tilde, zs, h


def verify(pk, message, sig, ctx=b""):
    """True iff `sig` is a valid pure ML-DSA-44 signature of `message` under `pk` and context `ctx`."""
    if len(pk) != PK_LEN or len(sig) != SIG_LEN or len(ctx) > 255:
        return False
    decoded = decode_sig(sig)
    if decoded is None:
        return False
    c_tilde, zs, h = decoded
    if sum(map(sum, h)) > OMEGA:
        return False
    if any(abs(c if c < Q // 2 else c - Q) >= GAMMA1 - BETA for z in zs for c in z):
        return False
    rho, t1 = decode_pk(pk)
    A = expand_a(rho)
    tr = shake256(pk, 64)
    mu = shake256(tr + bytes([0, len(ctx)]) + ctx + message, 64)
    c_hat = ntt(sample_in_ball(c_tilde))
    z_hat = [ntt([x % Q for x in z]) for z in zs]
    t1_hat = [ntt([(x << D) % Q for x in t]) for t in t1]
    w1 = []
    for i in range(K):
        acc = [0] * 256
        for j in range(L):
            Aij, zj = A[i][j], z_hat[j]
            acc = [(a + x * y) % Q for a, x, y in zip(acc, Aij, zj)]
        acc = [(a - c * t) % Q for a, c, t in zip(acc, c_hat, t1_hat[i])]
        w = inv_ntt(acc)
        w1.append([use_hint(h[i][n], w[n]) for n in range(256)])
    packed = bytearray()
    for poly in w1:
        acc = 0
        for n, v in enumerate(poly):
            acc |= v << (6 * n)
        packed += acc.to_bytes(192, "little")
    return shake256(mu + bytes(packed), C_TILDE) == c_tilde


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    rd = lambda p: open(p, "rb").read()
    ok = verify(rd(sys.argv[1]), rd(sys.argv[2]), rd(sys.argv[3]), rd(sys.argv[4]) if len(sys.argv) == 5 else b"")
    print("VALID" if ok else "INVALID")
    sys.exit(0 if ok else 1)
