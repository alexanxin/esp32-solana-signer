#pragma once
// The PIN vault's own little storage for the C3, in a flash partition of its own.
// Why not NVS: the Arduino build has no encrypted NVS, but the chip's flash encryption
// can encrypt any partition flagged "encrypted" in the partition table. So the vault lives in
// plain bytes in such a partition and the chip does the locking.
//
// Layout: two 4 KB sectors, A and B. Each holds one 512-byte record (magic, counter, the
// vault slots, fail counter, flags, CRC). A save writes the OTHER sector first, checks it, and
// only then erases the old one. A power cut leaves one good record, old or new, never none.
// Knows nothing about ESP32 itself: the flash access is a small interface (FlashIO), so the
// same code is tested on a computer.
#include <stddef.h>
#include <stdint.h>

struct FlashIO {
  virtual ~FlashIO() {}
  virtual bool read(size_t offset, uint8_t* out, size_t len) = 0;
  virtual bool eraseSector(int sector) = 0;                      // sector 0 or 1
  virtual bool write(size_t offset, const uint8_t* in, size_t len) = 0;  // len multiple of 16
};

constexpr size_t kStoreSector = 4096;
constexpr size_t kStoreRecord = 512;
constexpr size_t kStoreVaultLen = 123;  // = kVaultSize (checked in seed_store.cpp)
constexpr int kStoreSlots = 3;

// Same method names as Preferences, only the ones seed_store.cpp uses.
class SignerStore {
 public:
  explicit SignerStore(FlashIO* io);
  SignerStore();  // the real partition (ESP32 only, signer_store_flash.cpp)
  bool begin(const char* ns, bool readOnly);     // ns is ignored (one folder)
  void end();
  size_t getBytes(const char* key, void* buf, size_t maxLen);
  size_t getBytesLength(const char* key);
  size_t putBytes(const char* key, const void* buf, size_t len);
  uint8_t getUChar(const char* key, uint8_t def = 0);
  size_t putUChar(const char* key, uint8_t value);
  bool isKey(const char* key);
  bool remove(const char* key);
  bool clear();

 private:
  struct Record {
    uint8_t vaults[kStoreSlots][kStoreVaultLen];
    uint8_t plain[64];
    uint8_t present;  // bit 0-2: vault slots, bit 3: plain seed
    uint8_t fails;
    uint8_t words;
    uint8_t autolock;  // auto-lock minutes chosen by the user (0 = default)
  };
  bool load();
  bool save();
  int slotOf(const char* key) const;

  FlashIO* io_;
  Record rec_;
  uint32_t seq_ = 0;
  int sector_ = -1;  // sector holding the newest record, -1 = none
  bool open_ = false;
  bool readOnly_ = true;
};

// The real partition ("vault", 8 KB, encrypted flag). Defined in signer_store_flash.cpp.
FlashIO* signerFlashIO();
