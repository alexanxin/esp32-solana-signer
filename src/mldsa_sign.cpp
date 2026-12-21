#include "mldsa_sign.h"

#include <stdlib.h>
#include <string.h>

#include "curve_check.h"
#include "keys.h"
#include "sha256.h"

extern "C" {
#include "mldsa_native.h"
}

static_assert(MLDSA44_PUBLICKEYBYTES == kMlDsaPublicKeySize, "ML-DSA-44 public key size");
static_assert(MLDSA44_SECRETKEYBYTES == kMlDsaSecretKeySize, "ML-DSA-44 secret key size");
static_assert(MLDSA44_BYTES == kMlDsaSignatureSize, "ML-DSA-44 signature size");

// mldsa-native asks for fresh random bytes when signing (the "hedged" mode FIPS 204
// recommends; the Rust reference does the same).
#ifdef ARDUINO
#include <Arduino.h>
#include <esp_random.h>
extern "C" int randombytes(uint8_t* out, size_t n) {
  esp_fill_random(out, n);  // true random while the radio is on (Signer mode: Bluetooth)
  return 0;
}
#else
#include <stdio.h>
extern "C" int randombytes(uint8_t* out, size_t n) {
  FILE* f = fopen("/dev/urandom", "rb");
  if (!f) return -1;
  size_t got = fread(out, 1, n, f);
  fclose(f);
  return got == n ? 0 : -1;
}
#endif

bool mldsaWalletSeed(uint8_t seed32[32]) {
  if (!hasSeed()) return false;
  const uint32_t path[5] = {44, 501, 0, 0, kMlDsaPathIndex};  // all hardened (deriveKey adds ')
  deriveKey(path, 5, seed32);
  return true;
}

void mldsaXi(const uint8_t seed32[32], uint8_t xi[32]) {
  static const char kLabel[] = "solana-ml-dsa-44-key-derive-v1";
  Sha256 h;
  sha256Init(&h);
  sha256Update(&h, kLabel, sizeof kLabel - 1);
  sha256Update(&h, seed32, 32);
  sha256Final(&h, xi);
}

bool mldsaKeyPair(const uint8_t seed32[32], uint8_t publicKey[kMlDsaPublicKeySize],
                  uint8_t secretKey[kMlDsaSecretKeySize]) {
  uint8_t xi[32];
  mldsaXi(seed32, xi);
  int rc = mldsa_keypair_internal(publicKey, secretKey, xi);
  wipe(xi, sizeof xi);
  return rc == 0;
}

bool typedSignerAddress(const uint8_t publicKey[kMlDsaPublicKeySize], uint8_t address[32],
                        uint8_t* bump) {
  static const char kSeedLabel[] = "typed-signer";
  static const char kPda[] = "ProgramDerivedAddress";
  static const uint8_t kSystemProgram[32] = {0};
  const uint8_t scheme = 0x01;  // ML-DSA-44
  uint8_t pkHash[32];
  Sha256 h;
  sha256Init(&h);
  sha256Update(&h, publicKey, kMlDsaPublicKeySize);
  sha256Final(&h, pkHash);
  for (int b = 255; b >= 0; b--) {
    uint8_t bb = (uint8_t)b;
    sha256Init(&h);
    sha256Update(&h, kSeedLabel, sizeof kSeedLabel - 1);
    sha256Update(&h, &scheme, 1);
    sha256Update(&h, pkHash, 32);
    sha256Update(&h, &bb, 1);
    sha256Update(&h, kSystemProgram, 32);
    sha256Update(&h, kPda, sizeof kPda - 1);
    sha256Final(&h, address);
    if (!onEd25519Curve(address)) {
      *bump = bb;
      return true;
    }
  }
  return false;
}

bool mldsaSignWithContext(const uint8_t secretKey[kMlDsaSecretKeySize], const uint8_t* message,
                          size_t len, const uint8_t context[32],
                          uint8_t signature[kMlDsaSignatureSize]) {
  return mldsa_signature(signature, message, len, context, 32, secretKey) == 0;
}

bool mldsaVerifyWithContext(const uint8_t publicKey[kMlDsaPublicKeySize], const uint8_t* message,
                            size_t len, const uint8_t context[32],
                            const uint8_t signature[kMlDsaSignatureSize]) {
  return mldsa_verify(signature, message, len, context, 32, publicKey) == 0;
}

// ---- The wallet's key, one job at a time ----

namespace {

struct Job {
  const uint8_t* message;  // null: public key only
  size_t len;
  uint8_t* publicKey;  // public key request: 1312 bytes
  uint8_t* address;    // public key request: 32 bytes
  uint8_t* bump;
  uint8_t* typedSig;   // sign request: 3734 bytes
  volatile bool done;
  bool ok;
};

MlDsaStats gStats;
void (*gWaitHook)() = nullptr;

uint32_t nowMs() {
#ifdef ARDUINO
  return millis();
#else
  return 0;
#endif
}

void runJob(Job* job) {
  bool ok = false;
  uint8_t seed32[32];
  // Secret key on the heap, not the stack: the CYD's helper stack stays small.
  uint8_t* sk = (uint8_t*)malloc(kMlDsaSecretKeySize);
  // A sign request writes the public key straight into its answer.
  uint8_t* pk = job->typedSig ? job->typedSig + 2 : job->publicKey;
  uint8_t addr[32], bump = 0;
  gStats = MlDsaStats{};
  if (sk && mldsaWalletSeed(seed32)) {
    uint32_t t0 = nowMs();
    ok = mldsaKeyPair(seed32, pk, sk) && typedSignerAddress(pk, addr, &bump);
    gStats.keygenMs = nowMs() - t0;
    if (ok && job->typedSig) {
      uint32_t t1 = nowMs();
      ok = mldsaSignWithContext(sk, job->message, job->len, addr,
                                job->typedSig + 2 + kMlDsaPublicKeySize);
      gStats.signMs = nowMs() - t1;
      job->typedSig[0] = 0x01;  // scheme: ML-DSA-44
      job->typedSig[1] = bump;
    } else if (ok) {
      memcpy(job->address, addr, 32);
      *job->bump = bump;
    }
  }
  wipe(seed32, sizeof seed32);
  if (sk) {
    wipe(sk, kMlDsaSecretKeySize);
    free(sk);
  }
  job->ok = ok;
}

}  // namespace

const MlDsaStats& mldsaLastStats() { return gStats; }
void setMlDsaWaitHook(void (*hook)()) { gWaitHook = hook; }

#ifdef ARDUINO
// ML-DSA keeps its working rows on the stack (~12 KB with MLD_CONFIG_REDUCE_RAM, measured on
// the C3); the Arduino loop task has 8 KB. 24 KB leaves room and is freed again right after.
constexpr uint32_t kTaskStack = 24 * 1024;

static void jobTask(void* arg) {
  Job* job = (Job*)arg;
  runJob(job);
  gStats.stackUnused = uxTaskGetStackHighWaterMark(nullptr);  // bytes on ESP-IDF
  gStats.heapFree = ESP.getFreeHeap();
  gStats.heapMin = ESP.getMinFreeHeap();
  job->done = true;
  vTaskDelete(nullptr);
}

static bool runInBigTask(Job* job) {
  job->done = false;
  if (xTaskCreate(jobTask, "mldsa", kTaskStack, job, 1, nullptr) != pdPASS) {
    Serial.println("mldsa: not enough free memory for its stack");
    return false;
  }
  while (!job->done) {
    if (gWaitHook) gWaitHook();
    delay(10);
  }
  Serial.printf("mldsa: keygen %u ms, sign %u ms, stack unused %u of %u, heap free %u, min %u\n",
                (unsigned)gStats.keygenMs, (unsigned)gStats.signMs, (unsigned)gStats.stackUnused,
                (unsigned)kTaskStack, (unsigned)gStats.heapFree, (unsigned)gStats.heapMin);
  return job->ok;
}
#else
static bool runInBigTask(Job* job) {  // computer tests: plenty of stack already
  runJob(job);
  job->done = true;
  return job->ok;
}
#endif

bool mldsaWalletPublicKey(uint8_t publicKey[kMlDsaPublicKeySize], uint8_t address[32],
                          uint8_t* bump) {
  Job job = {nullptr, 0, publicKey, address, bump, nullptr, false, false};
  return runInBigTask(&job);
}

bool mldsaWalletSign(const uint8_t* message, size_t len, uint8_t typedSignature[kTypedSignatureSize]) {
  Job job = {message, len, nullptr, nullptr, nullptr, typedSignature, false, false};
  return runInBigTask(&job);
}
