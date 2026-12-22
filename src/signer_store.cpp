#include "signer_store.h"

#include <string.h>

namespace {

constexpr uint32_t kMagic = 0x53494731;  // "SIG1"

uint32_t crc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

// Record bytes: magic(4) seq(4) vaults(369) plain(64) present fails words autolock, zero pad, crc(4).
void pack(uint8_t out[kStoreRecord], uint32_t seq, const uint8_t* vaults, const uint8_t* plain,
          uint8_t present, uint8_t fails, uint8_t words, uint8_t autolock) {
  memset(out, 0, kStoreRecord);
  memcpy(out, &kMagic, 4);
  memcpy(out + 4, &seq, 4);
  size_t p = 8;
  memcpy(out + p, vaults, kStoreSlots * kStoreVaultLen);
  p += kStoreSlots * kStoreVaultLen;
  memcpy(out + p, plain, 64);
  p += 64;
  out[p++] = present;
  out[p++] = fails;
  out[p++] = words;
  out[p++] = autolock;
  uint32_t crc = crc32(out, kStoreRecord - 4);
  memcpy(out + kStoreRecord - 4, &crc, 4);
}

}  // namespace

SignerStore::SignerStore(FlashIO* io) : io_(io) {
  memset(&rec_, 0, sizeof rec_);
}

int SignerStore::slotOf(const char* key) const {
  if (!strcmp(key, "vault")) return 0;
  if (!strcmp(key, "vault2")) return 1;
  if (!strcmp(key, "vault3")) return 2;
  return -1;
}

// Reads both sectors, keeps the valid one with the higher counter.
bool SignerStore::load() {
  memset(&rec_, 0, sizeof rec_);
  seq_ = 0;
  sector_ = -1;
  for (int s = 0; s < 2; s++) {
    uint8_t raw[kStoreRecord];
    if (!io_->read((size_t)s * kStoreSector, raw, sizeof raw)) continue;
    uint32_t magic, seq, crc;
    memcpy(&magic, raw, 4);
    memcpy(&seq, raw + 4, 4);
    memcpy(&crc, raw + kStoreRecord - 4, 4);
    if (magic != kMagic || crc != crc32(raw, kStoreRecord - 4)) continue;
    if (sector_ >= 0 && seq <= seq_) continue;
    seq_ = seq;
    sector_ = s;
    size_t p = 8;
    memcpy(rec_.vaults, raw + p, kStoreSlots * kStoreVaultLen);
    p += kStoreSlots * kStoreVaultLen;
    memcpy(rec_.plain, raw + p, 64);
    p += 64;
    rec_.present = raw[p++];
    rec_.fails = raw[p++];
    rec_.words = raw[p++];
    rec_.autolock = raw[p++];
  }
  return true;  // no valid record = empty store, which is normal on first start
}

// Writes the next record into the other sector, reads it back, then erases the old sector.
bool SignerStore::save() {
  int target = sector_ == 0 ? 1 : 0;
  uint8_t raw[kStoreRecord];
  pack(raw, seq_ + 1, &rec_.vaults[0][0], rec_.plain, rec_.present, rec_.fails, rec_.words, rec_.autolock);
  if (!io_->eraseSector(target)) return false;
  if (!io_->write((size_t)target * kStoreSector, raw, sizeof raw)) return false;
  uint8_t back[kStoreRecord];
  if (!io_->read((size_t)target * kStoreSector, back, sizeof back) ||
      memcmp(back, raw, sizeof raw) != 0)
    return false;
  int old = sector_;
  seq_ += 1;
  sector_ = target;
  if (old >= 0) io_->eraseSector(old);  // the old copy must not linger
  return true;
}

bool SignerStore::begin(const char*, bool readOnly) {
  open_ = load();
  readOnly_ = readOnly;
  return open_;
}

void SignerStore::end() { open_ = false; }

size_t SignerStore::getBytesLength(const char* key) {
  if (!open_) return 0;
  int s = slotOf(key);
  if (s >= 0) return (rec_.present >> s) & 1 ? kStoreVaultLen : 0;
  if (!strcmp(key, "seed")) return (rec_.present >> 3) & 1 ? 64 : 0;
  return 0;
}

size_t SignerStore::getBytes(const char* key, void* buf, size_t maxLen) {
  size_t n = getBytesLength(key);
  if (n == 0 || maxLen < n) return 0;
  int s = slotOf(key);
  memcpy(buf, s >= 0 ? rec_.vaults[s] : rec_.plain, n);
  return n;
}

size_t SignerStore::putBytes(const char* key, const void* buf, size_t len) {
  if (!open_ || readOnly_) return 0;
  int s = slotOf(key);
  Record keep = rec_;
  if (s >= 0 && len == kStoreVaultLen) {
    memcpy(rec_.vaults[s], buf, len);
    rec_.present |= (uint8_t)(1u << s);
  } else if (!strcmp(key, "seed") && len == 64) {
    memcpy(rec_.plain, buf, len);
    rec_.present |= 8;
  } else {
    return 0;
  }
  if (!save()) {
    rec_ = keep;
    return 0;
  }
  return len;
}

uint8_t SignerStore::getUChar(const char* key, uint8_t def) {
  if (!open_) return def;
  if (!strcmp(key, "fails")) return rec_.fails;
  if (!strcmp(key, "words")) return rec_.words;
  if (!strcmp(key, "autolock")) return rec_.autolock;
  return def;
}

size_t SignerStore::putUChar(const char* key, uint8_t value) {
  if (!open_ || readOnly_) return 0;
  Record keep = rec_;
  if (!strcmp(key, "fails")) rec_.fails = value;
  else if (!strcmp(key, "words")) rec_.words = value;
  else if (!strcmp(key, "autolock")) rec_.autolock = value;
  else return 0;
  if (!save()) {
    rec_ = keep;
    return 0;
  }
  return 1;
}

bool SignerStore::isKey(const char* key) { return getBytesLength(key) > 0; }

bool SignerStore::remove(const char* key) {
  if (!open_ || readOnly_) return false;
  int s = slotOf(key);
  Record keep = rec_;
  if (s >= 0) {
    memset(rec_.vaults[s], 0, kStoreVaultLen);
    rec_.present &= (uint8_t) ~(1u << s);
  } else if (!strcmp(key, "seed")) {
    memset(rec_.plain, 0, 64);
    rec_.present &= (uint8_t)~8u;
  } else {
    return false;
  }
  if (!save()) {
    rec_ = keep;
    return false;
  }
  return true;
}

// Wipe: one write with everything empty. The old sector is erased inside save().
bool SignerStore::clear() {
  if (!open_ || readOnly_) return false;
  memset(&rec_, 0, sizeof rec_);
  return save();
}
