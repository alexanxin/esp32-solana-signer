#include "tx_v2.h"

#include <string.h>

namespace {

struct Reader {
  const uint8_t* p;
  size_t left;
  bool ok;
  const uint8_t* take(size_t n) {
    if (!ok || n > left) {
      ok = false;
      return nullptr;
    }
    const uint8_t* at = p;
    p += n;
    left -= n;
    return at;
  }
  uint8_t u8() {
    const uint8_t* b = take(1);
    return b ? b[0] : 0;
  }
  uint64_t le(size_t n) {
    const uint8_t* b = take(n);
    uint64_t v = 0;
    for (size_t i = 0; b && i < n; i++) v |= (uint64_t)b[i] << (8 * i);
    return v;
  }
};

constexpr uint32_t kPriorityFee = 0b11, kComputeLimit = 0b100, kLoadedData = 0b1000,
                   kHeap = 0b10000, kKnownBits = 0b11111;
constexpr size_t kMaxInstructions = 64;  // far more than any real request

}  // namespace

bool decodeV2Message(const uint8_t* message, size_t len, V2Summary* out) {
  memset(out, 0, sizeof *out);
  if (len > kMaxV2Message) return false;
  Reader r{message, len, true};
  if (r.u8() != 0x82) return false;
  uint8_t signers = r.u8(), roSigned = r.u8(), roUnsigned = r.u8();
  uint32_t mask = (uint32_t)r.le(4);
  r.take(32);  // recent blockhash
  uint8_t nIx = r.u8(), nKeys = r.u8();
  const uint8_t* keys = r.take((size_t)nKeys * 32);
  if (!r.ok) return false;
  // Same rules as the SDK's validate(): a writable signer pays; masks are all-or-nothing.
  if (signers == 0 || roSigned >= signers || nKeys < (unsigned)signers + roUnsigned) return false;
  if (mask & ~kKnownBits) return false;
  if ((mask & kPriorityFee) && (mask & kPriorityFee) != kPriorityFee) return false;
  if (mask & kPriorityFee) {
    out->hasPriorityFee = true;
    out->priorityFee = r.le(8);
  }
  if (mask & kComputeLimit) {
    out->hasComputeLimit = true;
    out->computeLimit = (uint32_t)r.le(4);
  }
  if (mask & kLoadedData) r.le(4);
  if (mask & kHeap) r.le(4);
  if (nIx > kMaxInstructions) return false;

  uint8_t prog[kMaxInstructions], nAcc[kMaxInstructions];
  uint16_t dataLen[kMaxInstructions];
  for (unsigned i = 0; i < nIx; i++) {
    prog[i] = r.u8();
    nAcc[i] = r.u8();
    dataLen[i] = (uint16_t)r.le(2);
    if (prog[i] == 0 || prog[i] >= nKeys) return false;
  }
  const uint8_t* firstAcc = nullptr;
  const uint8_t* firstData = nullptr;
  for (unsigned i = 0; i < nIx; i++) {
    const uint8_t* acc = r.take(nAcc[i]);
    const uint8_t* data = r.take(dataLen[i]);
    if (!r.ok) return false;
    for (unsigned a = 0; a < nAcc[i]; a++)
      if (acc[a] >= nKeys) return false;
    if (i == 0) {
      firstAcc = acc;
      firstData = data;
    }
  }
  if (!r.ok || r.left != 0) return false;  // nothing may hide after the last instruction

  out->valid = true;
  out->signers = signers;
  out->instructions = nIx;
  memcpy(out->feePayer, keys, 32);

  // A SOL transfer: System Program (all zero bytes), data = u32 2 | u64 lamports,
  // accounts = [from, to], from = the fee payer, to = writable and not a signer.
  static const uint8_t kSystemProgram[32] = {0};
  if (nIx != 1 || signers != 1) return true;
  if (memcmp(keys + prog[0] * 32, kSystemProgram, 32) != 0) return true;
  if (nAcc[0] != 2 || dataLen[0] != 12) return true;
  if (firstData[0] != 2 || firstData[1] || firstData[2] || firstData[3]) return true;
  uint8_t from = firstAcc[0], to = firstAcc[1];
  bool toWritable = to >= signers && to < nKeys - roUnsigned;
  if (from != 0 || !toWritable) return true;
  memcpy(out->to, keys + to * 32, 32);
  out->lamports = 0;
  for (int b = 0; b < 8; b++) out->lamports |= (uint64_t)firstData[4 + b] << (8 * b);
  out->isTransfer = true;
  return true;
}
