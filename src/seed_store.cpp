#include "seed_store.h"

#include <Arduino.h>
#include <Preferences.h>  // simple key-value storage in flash ("NVS")
#include "signer_store.h"
#include <esp_random.h>   // esp_fill_random(): hardware random numbers
#include <string.h>

#include "keys.h"  // wipe()
#include "pin_vault.h"

#ifdef SIGLY_FLASH_VAULT
// C3: the vault lives in its own flash partition that the chip can encrypt (signer_store.h).
using SignerPrefs = SignerStore;
static_assert(kStoreVaultLen == kVaultSize, "vault size changed: update signer_store.h");
static_assert(kStoreSlots == kSlots, "slot count changed: update signer_store.h");
#else
using SignerPrefs = Preferences;
#endif

namespace {

// Where it lives in flash: a "folder" (namespace) and names inside it.
const char* kNamespace = "signer";
const char* kPlainKey = "seed";
const char* kVaultKey = "vault";
const char* const kSlotKeys[kSlots] = {"vault", "vault2", "vault3"};  // slot 0 = the old key
const char* kFailsKey = "fails";
const char* kWordsKey = "words";  // 1 = the seed came from recovery words

void logHeap(const char* when) {
  Serial.printf("[%6lu ms] %s: free heap %u, biggest block %u\n", millis(), when,
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
}

// Reads every slot into `vaults`. A missing slot 1 or 2 (a vault from before slots existed)
// gets a decoy, saved at once so the flash always shows three. False: slot 0 is missing.
bool readSlots(SignerPrefs& prefs, uint8_t vaults[kSlots][kVaultSize]) {
  if (prefs.getBytes(kSlotKeys[0], vaults[0], kVaultSize) != kVaultSize) return false;
  for (int i = 1; i < kSlots; i++) {
    if (prefs.getBytes(kSlotKeys[i], vaults[i], kVaultSize) == kVaultSize) continue;
    uint8_t noise[kVaultSize - 3];
    esp_fill_random(noise, sizeof noise);
    vaultDecoy(noise, vaults[i]);
    prefs.putBytes(kSlotKeys[i], vaults[i], kVaultSize);
  }
  return true;
}

// Locks `seed` into slot `slot` with a check before and after writing (see saveVault).
bool sealSlot(SignerPrefs& prefs, int slot, const uint8_t seed[64], const char* pin) {
  uint8_t random40[kVaultRandomSize];
  esp_fill_random(random40, sizeof random40);  // fresh salt + nonce every time

  uint8_t vault[kVaultSize];
  logHeap("before Argon2");
  uint32_t t0 = millis();
  bool sealed = vaultSeal(seed, pin, random40, vault);
  Serial.printf("[%6lu ms] Argon2 took %lu ms\n", millis(), (unsigned long)(millis() - t0));
  if (!sealed) {
    Serial.println("vault: could not lock (PIN not allowed or no memory)");
    return false;
  }

  // Open the new vault once in RAM BEFORE writing anything: if it doesn't give back the
  // same seed, nothing in flash changes.
  uint8_t check[64];
  bool ok = vaultOpen(vault, pin, check) && memcmp(check, seed, 64) == 0;
  wipe(check, sizeof check);
  if (!ok) {
    Serial.println("vault: check FAILED, nothing changed");
    return false;
  }

  prefs.putBytes(kSlotKeys[slot], vault, kVaultSize);
  uint8_t back[kVaultSize];
  ok = prefs.getBytes(kSlotKeys[slot], back, kVaultSize) == kVaultSize &&
       memcmp(back, vault, kVaultSize) == 0;
  if (!ok) Serial.println("vault: flash read-back FAILED");
  return ok;
}

}  // namespace

SeedState seedState() {
  SignerPrefs prefs;
  prefs.begin(kNamespace, true);  // true = read only
  SeedState s = prefs.getBytesLength(kVaultKey) == kVaultSize ? SeedState::kVault
                : prefs.getBytesLength(kPlainKey) == 64     ? SeedState::kPlain
                                                            : SeedState::kNone;
  prefs.end();
  return s;
}

bool loadOrCreateSeed(uint8_t seed[64]) {
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);  // false = we may write

  // getBytes() copies what's saved into `seed` and tells us how many bytes it found.
  // On the first boot nothing is saved, so it returns 0.
  size_t found = prefs.getBytes(kPlainKey, seed, 64);
  if (found != 64) {
    esp_fill_random(seed, 64);            // 64 random bytes
    prefs.putBytes(kPlainKey, seed, 64);  // save them in flash
    Serial.println("new seed created");
  } else {
    Serial.println("seed loaded from flash");
  }
  // Read it back from flash, to be sure it really got saved.
  found = prefs.getBytes(kPlainKey, seed, 64);
  prefs.end();
  return found == 64;  // true = we have a seed; false = no keys, everything gets refused
}

bool savePlainSeed(const uint8_t seed[64]) {
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  uint8_t back[64];
  bool ok = prefs.putBytes(kPlainKey, seed, 64) == 64 && prefs.getBytes(kPlainKey, back, 64) == 64 &&
            memcmp(back, seed, 64) == 0;
  if (ok) prefs.putUChar(kWordsKey, 1);
  prefs.end();
  wipe(back, sizeof back);
  return ok;
}

void newEntropy(uint8_t entropy[32]) { esp_fill_random(entropy, 32); }

bool loadPlainSeed(uint8_t seed[64]) {
  SignerPrefs prefs;
  prefs.begin(kNamespace, true);
  size_t found = prefs.getBytes(kPlainKey, seed, 64);
  prefs.end();
  return found == 64;
}

bool saveVault(const uint8_t seed[64], const char* pin) {
  if (!newPinAllowed(pin)) return false;
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  bool ok = sealSlot(prefs, 0, seed, pin);
  if (ok) {
    // The unlocked copy goes, if there is one (asking first avoids a harmless
    // "NOT_FOUND" error line in the log). Only the vaults stay.
    if (prefs.isKey(kPlainKey)) prefs.remove(kPlainKey);
    prefs.putUChar(kFailsKey, 0);
    uint8_t vaults[kSlots][kVaultSize];
    readSlots(prefs, vaults);  // decoys into empty slots 1 and 2
    Serial.println("vault: seed locked with your PIN and saved");
  }
  prefs.end();
  return ok;
}

SlotSaveResult saveVaultSlot(int slot, const uint8_t seed[64], const char* pin) {
  if (slot < 1 || slot >= kSlots || !newPinAllowed(pin)) return SlotSaveResult::kFailed;
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  uint8_t vaults[kSlots][kVaultSize];
  if (!readSlots(prefs, vaults)) {
    prefs.end();
    return SlotSaveResult::kFailed;
  }
  // The same PIN on two slots would only ever open the first one.
  uint8_t other[64];
  int taken = vaultOpenAny(vaults, kSlots, pin, other);
  wipe(other, sizeof other);
  if (taken >= 0 && taken != slot) {
    prefs.end();
    return SlotSaveResult::kPinTaken;
  }
  bool ok = sealSlot(prefs, slot, seed, pin);
  prefs.end();
  Serial.printf("vault: slot %d %s\n", slot + 1, ok ? "saved" : "NOT saved");
  return ok ? SlotSaveResult::kOk : SlotSaveResult::kFailed;
}

int failedTries() {
  SignerPrefs prefs;
  prefs.begin(kNamespace, true);
  int n = prefs.getUChar(kFailsKey, 0);
  prefs.end();
  return n;
}

int triesLeft() {
  int left = kMaxTries - failedTries();
  return left > 0 ? left : 0;
}

void wipeEverything() {
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  // clear() removes every key in our "signer" folder at once: vault, plain seed, counter,
  // words flag. Other folders (the saved brightness) stay.
  prefs.clear();
  prefs.end();
  Serial.println("!!! Sigly erased: vault and counter gone");
}

bool hasRecoveryWords() {
  SignerPrefs prefs;
  prefs.begin(kNamespace, true);
  bool yes = prefs.getUChar(kWordsKey, 0) == 1;
  prefs.end();
  return yes;
}

void setHasRecoveryWords(bool yes) {
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  prefs.putUChar(kWordsKey, yes ? 1 : 0);
  prefs.end();
}

UnlockResult unlockVault(const char* pin, uint8_t seed[64], int* slot) {
  // Already out of tries? That happens if the power was cut during the 3rd check
  // (the try was counted, see below, but the wipe never ran). Finish the job now.
  if (failedTries() >= kMaxTries) {
    wipeEverything();
    return UnlockResult::kWiped;
  }

  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  uint8_t vaults[kSlots][kVaultSize];
  if (!readSlots(prefs, vaults)) {
    prefs.end();
    return UnlockResult::kNoVault;
  }
  // Argon2 borrows its memory in one piece. Check first, so a full memory never counts
  // as a wrong PIN.
  for (int i = 0; i < kSlots; i++) {
    if (ESP.getMaxAllocHeap() < vaultWorkBytes(vaults[i]) + 1024) {
      prefs.end();
      return UnlockResult::kNoMemory;
    }
  }

  // Count the try as wrong BEFORE checking. If someone cuts the power during the check
  // to hide a wrong guess, it still counts.
  uint8_t fails = prefs.getUChar(kFailsKey, 0);
  prefs.putUChar(kFailsKey, fails < 250 ? fails + 1 : fails);

  logHeap("before Argon2");
  uint32_t t0 = millis();
  int opened = vaultOpenAny(vaults, kSlots, pin, seed);
  bool ok = opened >= 0;
  Serial.printf("[%6lu ms] Argon2 x%d took %lu ms\n", millis(), kSlots,
                (unsigned long)(millis() - t0));

  if (ok) {
    prefs.putUChar(kFailsKey, 0);
    Serial.println("vault: unlocked");  // never which slot: the log is readable over USB
  } else {
    Serial.printf("vault: wrong PIN (%d wrong in a row)\n", fails + 1);
  }

  // Locked with older settings (e.g. before they were tuned)? Lock it again with the
  // current ones, now that we have the PIN. If that fails, the old vault simply stays.
  if (ok && vaultNeedsUpgrade(vaults[opened])) {
    Serial.println("vault: upgrading lock settings");
    sealSlot(prefs, opened, seed, pin);
  }
  prefs.end();

  if (!ok && fails + 1 >= kMaxTries) {
    wipeEverything();
    return UnlockResult::kWiped;
  }
  if (slot != nullptr) *slot = opened;
  return ok ? UnlockResult::kOk : UnlockResult::kWrongPin;
}

uint8_t storedAutoLockMinutes() {
  SignerPrefs prefs;
  prefs.begin(kNamespace, true);
  uint8_t m = prefs.getUChar("autolock", 0);
  prefs.end();
  return m;
}

bool storeAutoLockMinutes(uint8_t minutes) {
  SignerPrefs prefs;
  prefs.begin(kNamespace, false);
  bool ok = prefs.putUChar("autolock", minutes) > 0;
  prefs.end();
  return ok;
}
