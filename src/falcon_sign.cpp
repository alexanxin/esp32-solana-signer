#include "falcon_sign.h"

#include <stdlib.h>
#include <string.h>

#include "monocypher.h"
#include "keys.h"

extern "C" {
#include "api.h"
#include "falcon_seeded.h"
}

#ifdef ARDUINO
#include <esp_random.h>
#else
#include <stdio.h>
#endif

// Falcon asks for fresh random bytes while signing (a "nonce", so two signatures of the same
// message look different). On the board they come from the chip's hardware random generator.
extern "C" int PQCLEAN_randombytes(uint8_t* out, size_t n) {
#ifdef ARDUINO
  esp_fill_random(out, n);
  return 0;
#else
  FILE* f = fopen("/dev/urandom", "rb");
  size_t got = f ? fread(out, 1, n, f) : 0;
  if (f) fclose(f);
  return got == n ? 0 : -1;
#endif
}

bool falconKeyFromSeed(const uint8_t seed[64], uint8_t publicKey[kFalconPublicKeySize],
                       uint8_t secretKey[kFalconSecretKeySize]) {
  // A "blender with a label": hash the wallet seed with a fixed name, so the Falcon seed is
  // tied to this wallet but tells nothing about the Solana keys.
  static const uint8_t label[] = "sigly-falcon-512 v1";
  uint8_t falconSeed[48];
  crypto_blake2b_keyed(falconSeed, sizeof falconSeed, label, sizeof label - 1, seed, 64);
  bool ok = sigly_falcon512_keypair_from_seed(publicKey, secretKey, falconSeed) == 0;
  crypto_wipe(falconSeed, sizeof falconSeed);
  return ok;
}

bool falconSign(const uint8_t secretKey[kFalconSecretKeySize], const uint8_t* message,
                size_t len, uint8_t signature[kFalconSignatureSize], size_t* usedLen) {
  uint8_t sig[PQCLEAN_FALCON512_CLEAN_CRYPTO_BYTES];
  // Falcon signatures vary a little in length. Almost all fit in 666 bytes; if one doesn't,
  // sign again (new nonce, new signature) rather than send something the vault refuses.
  for (int attempt = 0; attempt < 8; attempt++) {
    size_t n = 0;
    if (PQCLEAN_FALCON512_CLEAN_crypto_sign_signature(sig, &n, message, len, secretKey) != 0) {
      return false;
    }
    if (n <= kFalconSignatureSize) {
      memset(signature, 0, kFalconSignatureSize);
      memcpy(signature, sig, n);
      if (usedLen) *usedLen = n;
      return true;
    }
  }
  return false;
}

bool falconVerify(const uint8_t publicKey[kFalconPublicKeySize], const uint8_t* message,
                  size_t len, const uint8_t* signature, size_t usedLen) {
  return PQCLEAN_FALCON512_CLEAN_crypto_sign_verify(signature, usedLen, message, len,
                                                    publicKey) == 0;
}

// One piece of Falcon work for the helper task: make the key pair, then sign if asked.
struct FalconJob {
  const uint8_t* message;  // nullptr = only the public key
  size_t len;
  uint8_t* publicKey;      // out, may be nullptr
  uint8_t* signature;      // out, may be nullptr
  volatile bool done;
  bool ok;
};

static void runJob(FalconJob* job) {
  uint8_t* keys = (uint8_t*)malloc(kFalconPublicKeySize + kFalconSecretKeySize);  // heap: DRAM is full
  bool ok = keys != nullptr && deriveFalconKeys(keys, keys + kFalconPublicKeySize);
  if (ok && job->publicKey) memcpy(job->publicKey, keys, kFalconPublicKeySize);
  if (ok && job->message) {
    ok = falconSign(keys + kFalconPublicKeySize, job->message, job->len, job->signature);
  }
  if (keys) {
    crypto_wipe(keys, kFalconPublicKeySize + kFalconSecretKeySize);
    free(keys);
  }
  job->ok = ok;
  job->done = true;
}

static void (*gWaitHook)() = nullptr;
void setFalconWaitHook(void (*hook)()) { gWaitHook = hook; }

#ifdef ARDUINO
#include <Arduino.h>

static void jobTask(void* arg) {
  runJob((FalconJob*)arg);
  vTaskDelete(nullptr);
}

static bool runInBigTask(FalconJob* job) {
  job->done = false;
  if (xTaskCreate(jobTask, "falcon", 56 * 1024, job, 1, nullptr) != pdPASS) {
    Serial.println("falcon: not enough free memory for its stack");
    return false;
  }
  // Bluetooth runs in its own task meanwhile. The hook keeps the screen moving, so two
  // seconds of maths don't look like a frozen device.
  while (!job->done) {
    if (gWaitHook) gWaitHook();
    delay(10);
  }
  return job->ok;
}
#else
static bool runInBigTask(FalconJob* job) {  // computer tests: plenty of stack already
  runJob(job);
  return job->ok;
}
#endif

bool falconWalletPublicKey(uint8_t publicKey[kFalconPublicKeySize]) {
  FalconJob job = {nullptr, 0, publicKey, nullptr, false, false};
  return runInBigTask(&job);
}

bool falconWalletSign(const uint8_t* message, size_t len, uint8_t signature[kFalconSignatureSize]) {
  FalconJob job = {message, len, nullptr, signature, false, false};
  return runInBigTask(&job);
}

#if defined(ARDUINO) && defined(FALCON_SELFTEST)
#include <Arduino.h>

static void selfTestTask(void*) {
  // On the heap, not "static": static memory (DRAM) on the CYD is already full.
  uint8_t* buf = (uint8_t*)malloc(kFalconPublicKeySize + kFalconSecretKeySize + kFalconSignatureSize);
  if (!buf) {
    Serial.println("FALCON no memory for keys");
    vTaskDelete(nullptr);
    return;
  }
  uint8_t* pk = buf;
  uint8_t* sk = pk + kFalconPublicKeySize;
  uint8_t* sig = sk + kFalconSecretKeySize;
  uint8_t seed[64];
  for (int i = 0; i < 64; i++) seed[i] = (uint8_t)i;  // public test seed, not a wallet
  const uint8_t msg[] = "fortress-spend self test";
  size_t used = 0;
  uint32_t t0 = millis();
  bool k = falconKeyFromSeed(seed, pk, sk);
  uint32_t t1 = millis();
  bool s = k && falconSign(sk, msg, sizeof msg - 1, sig, &used);
  uint32_t t2 = millis();
  bool v = s && falconVerify(pk, msg, sizeof msg - 1, sig, used);
  Serial.printf("FALCON keygen %s %lu ms | sign %s %lu ms (%u bytes) | verify %s | stack left %u bytes\n",
                k ? "ok" : "FAIL", (unsigned long)(t1 - t0), s ? "ok" : "FAIL",
                (unsigned long)(t2 - t1), (unsigned)used, v ? "ok" : "FAIL",
                (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  crypto_wipe(sk, kFalconSecretKeySize);
  free(buf);
  vTaskDelete(nullptr);
}

void falconSelfTest() {
  // 56 KB of stack: Falcon signing keeps ~45 KB of scratch work on the stack.
  if (xTaskCreate(selfTestTask, "falcon", 56 * 1024, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("FALCON could not start: not enough free memory for its stack");
  }
}
#endif
