#include "signer_store.h"

#ifdef SIGLY_FLASH_VAULT
#include <Arduino.h>
#include <Preferences.h>
#include <esp_partition.h>

namespace {

// Talks to the "vault" partition. With flash encryption on, the chip encrypts what
// esp_partition_write() stores here and decrypts what esp_partition_read() returns.
class PartitionIO : public FlashIO {
 public:
  PartitionIO() {
    part_ = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "vault");
    if (!part_) Serial.println("vault: no 'vault' partition in this flash map");
    // Older firmware kept the vault, readable, in the normal NVS. Wipe that copy at once.
    Preferences old;
    if (old.begin("signer", false)) {
      if (old.isKey("vault") || old.isKey("seed")) Serial.println("vault: removed old plaintext copy");
      old.clear();
      old.end();
    }
  }
  bool read(size_t off, uint8_t* out, size_t len) override {
    return part_ && esp_partition_read(part_, off, out, len) == ESP_OK;
  }
  bool eraseSector(int s) override {
    return part_ && esp_partition_erase_range(part_, (size_t)s * kStoreSector, kStoreSector) == ESP_OK;
  }
  bool write(size_t off, const uint8_t* in, size_t len) override {
    return part_ && esp_partition_write(part_, off, in, len) == ESP_OK;
  }

 private:
  const esp_partition_t* part_ = nullptr;
};

}  // namespace

FlashIO* signerFlashIO() {
  static PartitionIO io;
  return &io;
}

SignerStore::SignerStore() : SignerStore(signerFlashIO()) {}
#endif
