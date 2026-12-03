Falcon-512 signing, the "clean" reference C code from PQClean (MIT, see LICENSE), copied
unchanged from the pqcrypto-falcon 0.4.1 crate. It makes the same signature format the
Fortress vault program checks (compressed, padded to 666 bytes by falcon_sign.cpp).

Only addition: `falcon_seeded.c`, key generation from a given seed instead of a random one.
