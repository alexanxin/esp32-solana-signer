#ifndef SIGLY_FALCON_SEEDED_H
#define SIGLY_FALCON_SEEDED_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Deterministic Falcon-512 key pair: pk 897 bytes, sk 1281 bytes. 0 on success. */
int sigly_falcon512_keypair_from_seed(uint8_t *pk, uint8_t *sk, const uint8_t seed[48]);
#ifdef __cplusplus
}
#endif
#endif
