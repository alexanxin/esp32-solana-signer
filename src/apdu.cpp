#include "apdu.h"

#include <stdlib.h>
#include <string.h>

#include "falcon_sign.h"
#include "keys.h"
#include "lock_state.h"
#include "mldsa_sign.h"
#include "tx_v2.h"
#include "vault_msg.h"

namespace {

constexpr uint16_t SW_OK = 0x9000;
constexpr uint16_t SW_WRONG_LENGTH = 0x6700;
constexpr uint16_t SW_USER_REFUSED = 0x6985;
constexpr uint16_t SW_INVALID_MESSAGE = 0x6a80;
constexpr uint16_t SW_MESSAGE_TOO_BIG = 0x6a83;
constexpr uint16_t SW_INVALID_PATH = 0x6a84;
constexpr uint16_t SW_UNKNOWN_INS = 0x6d00;
constexpr uint16_t SW_UNKNOWN_CLA = 0x6e00;
constexpr uint16_t SW_LOCKED = 0x5515;       // what a locked Ledger says
constexpr uint16_t SW_WRONG_PASS = 0x6982;
constexpr uint16_t SW_NO_WALLET = 0x6a88;
constexpr uint16_t SW_NO_MEMORY = 0x6a84;
constexpr uint16_t SW_TECHNICAL = 0x6f00;

// Version of the real Ledger Solana app we claim to be (app-solana Makefile, Nov 2026).
// Wallets sometimes refuse apps older than some minimum, so report a current one.
constexpr uint8_t kAppMajor = 1, kAppMinor = 16, kAppPatch = 0;

size_t putSw(uint8_t* out, size_t at, uint16_t sw) {
  out[at] = sw >> 8;
  out[at + 1] = sw & 0xff;
  return at + 2;
}

// E0 04: [blind signing enabled][pubkey display mode][major][minor][patch]
size_t getAppConfiguration(uint8_t* out) {
  out[0] = 0x01;  // blind signing on, so wallets don't stop at "enable blind signing"
  out[1] = 0x00;  // long pubkey display
  out[2] = kAppMajor;
  out[3] = kAppMinor;
  out[4] = kAppPatch;
  return putSw(out, 5, SW_OK);
}

// Reads a derivation path: [count n][n x uint32 big-endian], e.g. 44'/501'/0'/0'.
// Drops the 0x80 "hardened" bit (deriveKey adds it back; Solana paths are always hardened).
// Returns how many bytes it used, or 0 if the path is broken.
size_t readPath(const uint8_t* data, size_t dataLen, uint32_t path[5], size_t* pathLen) {
  if (dataLen < 1 || data[0] == 0 || data[0] > 5 || dataLen < 1 + data[0] * 4u) return 0;
  *pathLen = data[0];
  for (size_t i = 0; i < *pathLen; i++) {
    const uint8_t* p = data + 1 + i * 4;
    path[i] = ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]) &
              0x7fffffffu;
  }
  return 1 + *pathLen * 4;
}

// E0 05: answers with the real Solana address for the path (see keys.cpp).
size_t getPublicKey(const uint8_t* data, size_t dataLen, uint8_t* out) {
  uint32_t path[5];
  size_t pathLen;
  if (!readPath(data, dataLen, path, &pathLen)) return putSw(out, 0, SW_INVALID_PATH);

  uint8_t privateKey[32];
  deriveKey(path, pathLen, privateKey);
  publicKeyFromPrivate(privateKey, out);
  wipe(privateKey, sizeof privateKey);
  return putSw(out, 32, SW_OK);
}

// ---- Signing (E0 06 transaction, E0 07 off-chain message) ----
//
// First part:  data = [signer count = 1][path][message bytes...]
// Later parts: data = [more message bytes...]          (P2 has the 0x01 "extend" bit)
// Every part except the last has the 0x02 "more" bit; we answer 90 00 and keep collecting.
// On the last part we ask the human, then sign with Ed25519 and return the 64-byte signature.

constexpr size_t kMaxMessage = 1232;  // biggest possible Solana transaction
uint8_t gMessage[kMaxMessage];
size_t gMessageLen = 0;
uint32_t gSignPath[5];
size_t gSignPathLen = 0;
bool gCollecting = false;
ApprovalFn gApprove = nullptr;
ApprovalFn gVaultApprove = nullptr;
VaultSignedFn gVaultSigned = nullptr;  // optional: the CYD opens its receipt
SignedFn gSigned = nullptr;

size_t sign(uint8_t p2, const uint8_t* data, size_t dataLen, uint8_t* out) {
  bool extend = p2 & 0x01;
  bool more = p2 & 0x02;

  if (!extend) {  // first part: starts a new request
    gMessageLen = 0;
    gCollecting = false;
    if (dataLen < 1 || data[0] != 1) return putSw(out, 0, SW_INVALID_MESSAGE);
    size_t used = readPath(data + 1, dataLen - 1, gSignPath, &gSignPathLen);
    if (!used) return putSw(out, 0, SW_INVALID_PATH);
    data += 1 + used;
    dataLen -= 1 + used;
    gCollecting = true;
  } else if (!gCollecting) {
    return putSw(out, 0, SW_INVALID_MESSAGE);  // an "extend" with no first part
  }

  if (gMessageLen + dataLen > kMaxMessage) {
    gCollecting = false;
    return putSw(out, 0, SW_MESSAGE_TOO_BIG);
  }
  memcpy(gMessage + gMessageLen, data, dataLen);
  gMessageLen += dataLen;
  if (more) return putSw(out, 0, SW_OK);  // wait for the rest

  gCollecting = false;
  if (gApprove == nullptr || !gApprove(gMessage, gMessageLen)) {
    return putSw(out, 0, SW_USER_REFUSED);
  }

  uint8_t privateKey[32];
  deriveKey(gSignPath, gSignPathLen, privateKey);
  signMessage(privateKey, gMessage, gMessageLen, out);  // 64-byte signature into out[0..63]
  wipe(privateKey, sizeof privateKey);
  if (gSigned != nullptr) gSigned(out);
  return putSw(out, 64, SW_OK);
}

// E0 40: the Falcon public key. ~1.7 s on the board (the key is grown from the seed).
size_t falconPublicKey(uint8_t* out, size_t outCap) {
  if (outCap < kFalconPublicKeySize + 2) return putSw(out, 0, SW_WRONG_LENGTH);
  if (!falconWalletPublicKey(out)) return putSw(out, 0, SW_USER_REFUSED);
  return putSw(out, kFalconPublicKeySize, SW_OK);
}

// E0 41: a vault request, in one piece (94 bytes fit one command). Only that exact shape is
// ever Falcon-signed, so this key can't be tricked into signing anything else.
size_t falconSignVault(const uint8_t* data, size_t dataLen, uint8_t* out, size_t outCap) {
  if (outCap < kFalconSignatureSize + 2) return putSw(out, 0, SW_WRONG_LENGTH);
  VaultRequest req;
  if (!parseVaultMessage(data, dataLen, &req)) return putSw(out, 0, SW_INVALID_MESSAGE);
  if (gVaultApprove == nullptr || !gVaultApprove(data, dataLen)) {
    return putSw(out, 0, SW_USER_REFUSED);
  }
  bool ok = falconWalletSign(data, dataLen, out);
  if (gVaultSigned) gVaultSigned(ok);
  if (!ok) return putSw(out, 0, SW_USER_REFUSED);
  return putSw(out, kFalconSignatureSize, SW_OK);
}

// ---- Post-quantum (E0 42 public key, E0 43 sign a v2 message) ----

ApprovalFn gPqApprove = nullptr;
VaultSignedFn gPqSigned = nullptr;
uint8_t* gPqMessage = nullptr;  // on the heap only while a request is coming in
size_t gPqLen = 0;

void dropPqMessage() {
  free(gPqMessage);
  gPqMessage = nullptr;
  gPqLen = 0;
}

constexpr size_t kPqKeyAnswer = kMlDsaPublicKeySize + 1 + 32;

size_t pqPublicKey(uint8_t* out, size_t outCap) {
  if (outCap < kPqKeyAnswer + 2) return putSw(out, 0, SW_WRONG_LENGTH);
  uint8_t* bump = out + kMlDsaPublicKeySize;
  if (!mldsaWalletPublicKey(out, bump + 1, bump)) return putSw(out, 0, SW_USER_REFUSED);
  return putSw(out, kPqKeyAnswer, SW_OK);
}

size_t pqSign(uint8_t p2, const uint8_t* data, size_t dataLen, uint8_t* out, size_t outCap) {
  if (outCap < kTypedSignatureSize + 2) return putSw(out, 0, SW_WRONG_LENGTH);
  bool extend = p2 & 0x01, more = p2 & 0x02;
  if (!extend) {  // first part: a new request
    dropPqMessage();
    gPqMessage = (uint8_t*)malloc(kMaxV2Message);
    if (!gPqMessage) return putSw(out, 0, SW_MESSAGE_TOO_BIG);
  } else if (!gPqMessage) {
    return putSw(out, 0, SW_INVALID_MESSAGE);  // an "extend" with no first part
  }
  if (gPqLen + dataLen > kMaxV2Message) {
    dropPqMessage();
    return putSw(out, 0, SW_MESSAGE_TOO_BIG);
  }
  if (dataLen) memcpy(gPqMessage + gPqLen, data, dataLen);
  gPqLen += dataLen;
  if (more) return putSw(out, 0, SW_OK);  // wait for the rest

  V2Summary v2;
  // Only a plain SOL transfer is ever post-quantum signed, whatever the "Unknown
  // transactions" switch says: there is no blind signing for this key.
  if (!decodeV2Message(gPqMessage, gPqLen, &v2) || !v2.isTransfer) {
    dropPqMessage();
    return putSw(out, 0, SW_INVALID_MESSAGE);
  }
  // Only sign what pays from our own post-quantum address: Sigly works it out itself (the
  // phone never tells it), and that address is what the screen shows as "from".
  uint8_t address[32], bump;
  if (!mldsaWalletPublicKey(out, address, &bump)) {  // `out` is just scratch here
    dropPqMessage();
    return putSw(out, 0, SW_USER_REFUSED);
  }
  if (memcmp(v2.feePayer, address, 32) != 0) {
    dropPqMessage();
    return putSw(out, 0, SW_INVALID_MESSAGE);
  }
  if (gPqApprove == nullptr || !gPqApprove(gPqMessage, gPqLen)) {
    dropPqMessage();
    return putSw(out, 0, SW_USER_REFUSED);
  }
  bool ok = mldsaWalletSign(gPqMessage, gPqLen, out);
  dropPqMessage();
  if (gPqSigned) gPqSigned(ok);
  if (!ok) return putSw(out, 0, SW_USER_REFUSED);
  return putSw(out, kTypedSignatureSize, SW_OK);
}

const LockHooks* gLockHooks = nullptr;

size_t handleLockCommand(uint8_t ins, const uint8_t* data, size_t dataLen, uint8_t* out) {
  const LockHooks& h = *gLockHooks;
  switch (ins) {
    case 0x50: {
      if (!h.isLocked()) return putSw(out, 0, SW_OK);  // nothing to unlock
      // Copy to a terminated buffer: the passphrase may not be in the APDU as a C string.
      char pass[65];
      if (dataLen == 0 || dataLen >= sizeof pass) return putSw(out, 0, SW_WRONG_LENGTH);
      memcpy(pass, data, dataLen);
      pass[dataLen] = 0;
      if (!c3PassphraseAllowed(pass)) {  // not counted: it could never have been right
        wipe(pass, sizeof pass);
        return putSw(out, 0, SW_INVALID_MESSAGE);
      }
      int r = h.unlock(pass, dataLen);
      wipe(pass, sizeof pass);
      switch (r) {
        case 0: return putSw(out, 0, SW_OK);
        case 1:
          out[0] = (uint8_t)h.triesLeft();
          return putSw(out, 1, SW_WRONG_PASS);
        case 3: return putSw(out, 0, SW_NO_MEMORY);
        default: return putSw(out, 0, SW_NO_WALLET);  // wiped, or no vault
      }
    }
    case 0x51:
      h.lockNow();
      return putSw(out, 0, SW_OK);
    case 0x53: {  // auto-lock time: read, or set with one byte. Never while locked.
      if (h.isLocked()) return putSw(out, 0, SW_LOCKED);
      if (dataLen == 1) {
        if (!autoLockMinutesAllowed(data[0])) return putSw(out, 0, SW_INVALID_MESSAGE);
        if (!h.setAutoLockMinutes(data[0])) return putSw(out, 0, SW_TECHNICAL);
      } else if (dataLen != 0) {
        return putSw(out, 0, SW_WRONG_LENGTH);
      }
      out[0] = (uint8_t)h.autoLockMinutes();
      return putSw(out, 1, SW_OK);
    }
    case 0x52:
      out[0] = h.isLocked() ? 1 : 0;
      out[1] = (uint8_t)h.triesLeft();
      return putSw(out, 2, SW_OK);
  }
  return putSw(out, 0, SW_UNKNOWN_INS);
}

}  // namespace

void setPqApprovalCallback(ApprovalFn fn) { gPqApprove = fn; }
void setPqSignedCallback(VaultSignedFn fn) { gPqSigned = fn; }

size_t apduResponseCapacity(const uint8_t* apdu, size_t len) {
  if (len >= 2 && apdu[0] == 0xe0 && (apdu[1] == 0x42 || apdu[1] == 0x43)) {
    return kTypedSignatureSize + 2;
  }
  return 900;
}

void setVaultApprovalCallback(ApprovalFn fn) { gVaultApprove = fn; }
void setVaultSignedCallback(VaultSignedFn fn) { gVaultSigned = fn; }

void setApprovalCallback(ApprovalFn fn) { gApprove = fn; }
void setSignedCallback(SignedFn fn) { gSigned = fn; }

// B0 01: the OS-level "which app is running?" question. Wallets ask it first, to
// check that the Solana app is open (and not the home screen or another app).
//
// The answer is a row of bytes. In C a "row of bytes" is an array: out[0] is the
// first byte, out[1] the second, and so on. We fill it one byte at a time:
//
//   01                 format, always 1
//   06 S o l a n a     length of the name (6), then the 6 letters
//   06 1 . 1 6 . 0     length of the version (6), then the 6 characters
//   01 00              length of the flags (1), then the flag byte
//   90 00              status word "OK"
//
// 'S' in single quotes is C for "the byte of the letter S" (0x53).
size_t buildAppAndVersion(uint8_t* out, size_t outCap) {
  if (outCap < 19) return 0;  // not enough room: give up

  out[0] = 0x01;  // format

  out[1] = 6;  // name length
  out[2] = 'S';
  out[3] = 'o';
  out[4] = 'l';
  out[5] = 'a';
  out[6] = 'n';
  out[7] = 'a';

  out[8] = 6;  // version length
memcpy(out + 9, "1.16.0", 6);
  // TODO(human): write the 6 version characters '1' '.' '1' '6' '.' '0'
  // into out[9] to out[14], the same way the name is written above.

  out[15] = 1;  // flags length
  out[16] = 0;  // flags

  return putSw(out, 17, SW_OK);  // adds 90 00 at out[17], out[18]; returns 19
}

static size_t handleNormal(const uint8_t* apdu, size_t len, uint8_t* out, size_t outCap) {
  if (len < 4) return putSw(out, 0, SW_WRONG_LENGTH);
  uint8_t cla = apdu[0], ins = apdu[1];
  const uint8_t* data = len > 5 ? apdu + 5 : nullptr;
  size_t dataLen = len > 5 ? apdu[4] : 0;
  if (dataLen > len - 5) return putSw(out, 0, SW_WRONG_LENGTH);

  if (cla == 0xb0 && ins == 0x01) return buildAppAndVersion(out, outCap);
  if (cla == 0xb0) return putSw(out, 0, SW_UNKNOWN_INS);
  if (cla != 0xe0) return putSw(out, 0, SW_UNKNOWN_CLA);

  // No seed loaded = no keys. Say "not ready" (0x6985) instead of using zeros.
  if ((ins == 0x05 || ins == 0x06 || ins == 0x07 || ins == 0x40 || ins == 0x41 ||
       ins == 0x42 || ins == 0x43) &&
      !hasSeed()) {
    return putSw(out, 0, SW_USER_REFUSED);
  }

  switch (ins) {
    case 0x04:
      return getAppConfiguration(out);
    case 0x05:
      return getPublicKey(data, dataLen, out);
    case 0x06:  // sign transaction
    case 0x07:  // sign off-chain message
      if (outCap < 66) return putSw(out, 0, SW_WRONG_LENGTH);
      return sign(apdu[3], data, dataLen, out);
    case 0x40:
      return falconPublicKey(out, outCap);
    case 0x41:
      return falconSignVault(data, dataLen, out, outCap);
    case 0x42:
      return pqPublicKey(out, outCap);
    case 0x43:
      return pqSign(apdu[3], data, dataLen, out, outCap);
    default:
      return putSw(out, 0, SW_UNKNOWN_INS);
  }
}

void setLockHooks(const LockHooks* hooks) { gLockHooks = hooks; }

size_t handleApdu(const uint8_t* apdu, size_t len, uint8_t* out, size_t outCap) {
  if (gLockHooks == nullptr) return handleNormal(apdu, len, out, outCap);
  if (len < 4) return putSw(out, 0, SW_WRONG_LENGTH);
  uint8_t cla = apdu[0], ins = apdu[1];
  bool ours = cla == 0xe0 && (ins == 0x50 || ins == 0x51 || ins == 0x52 || ins == 0x53);
  size_t dataLen = len > 5 ? apdu[4] : 0;
  if (ours) {
    if (dataLen > (len > 5 ? len - 5 : 0)) return putSw(out, 0, SW_WRONG_LENGTH);
    return handleLockCommand(ins, len > 5 ? apdu + 5 : nullptr, dataLen, out);
  }
  if (gLockHooks->isLocked()) return putSw(out, 0, SW_LOCKED);  // even B0 01, like a Ledger
  size_t n = handleNormal(apdu, len, out, outCap);
  // A signature just made counts as use (public key and polling requests do not).
  bool signs = cla == 0xe0 && (ins == 0x06 || ins == 0x07 || ins == 0x41 || ins == 0x43);
  if (signs && n >= 2 && out[n - 2] == 0x90 && out[n - 1] == 0x00) gLockHooks->used();
  return n;
}

