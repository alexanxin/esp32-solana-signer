// ESP32 Solana signer: speaks the Ledger Solana protocol over BLE, logs every byte,
// signs after you approve (CYD: press and hold; C3: BOOT button).

#include <Arduino.h>

#ifdef BLEND_C3
#include <nvs_flash.h>
#endif
#include "apdu.h"
#include "approve.h"
#include "ble_transport.h"
#include "keys.h"
#include "seed_store.h"
#include "lock_state.h"
#include "log.h"
#include "falcon_sign.h"
#include "mldsa_sign.h"
#include "pq_recipe.h"
#ifdef BLEND_CYD
#include <esp_bt.h>  // esp_bt_controller_mem_release()

#include "dash_ui.h"
#include "mode.h"
#include "ui_cyd.h"
#else
#include "pair_window.h"
#include <esp_random.h>

#include "c3_setup.h"
#include "pin_vault.h"

static_assert(kMaxTries == kC3MaxTries, "seed_store.h and lock_state.h disagree");
#endif

// Name shown in the phone's Bluetooth scan. Deliberately not "Ledger".
#ifdef BLEND_C3
const char* DEVICE_NAME = "Sigly Mini";  // the screenless ESP32-C3 board; the CYD stays "Sigly"
#else
const char* DEVICE_NAME = "Sigly";
#endif

#ifdef BLEND_CYD
// Which mode this start is in (see mode.h). Dashboard = Wi-Fi, no Bluetooth, seed locked.
bool gDashboard = false;
#else
// Hold BOOT for 3 s to let a new phone pair (the C3 has no screen to ask on).
PairWindow gPairWindow;
// Hold 10 s, release, press again: new key and no paired phones.
ResetGesture gReset;

// First-time setup over the USB cable (c3_setup.h): 24 recovery words, shown once.
void setupSay(const char* line, void*) { Serial.println(line); }
void setupRandom(uint8_t* out, size_t len, void*) { esp_fill_random(out, len); }
// The passphrase chosen at the start of setup ("SETUP <passphrase>"). The wallet is saved
// locked with it, so a new Sigly Mini never starts as an open wallet. Wiped as soon as setup
// is over, whatever the outcome.
char gSetupPass[65];
bool gLocked = false;  // see "The lock" below
AutoLock gAutoLock;
// Opens the idle timer with the time the user chose (1, 2, 5 or 10 minutes; default 5).
void openAutoLock() {
  gAutoLock.setIdleMs(autoLockMs(storedAutoLockMinutes()));
  gAutoLock.open(millis());
}
int currentAutoLockMinutes() {
  uint8_t m = storedAutoLockMinutes();
  return autoLockMinutesAllowed(m) ? m : kC3AutoLockDefaultMin;
}
bool setupSave(const uint8_t seed[64], void*) {
  if (!c3PassphraseAllowed(gSetupPass) || !saveVault(seed, gSetupPass)) return false;
  setHasRecoveryWords(true);  // the seed came from the 24 words
  setSeed(seed);              // signing works right away
  gLocked = false;
  openAutoLock();
  // The public address, so the setup page can show it (before the DONE line). Old pages
  // ignore this line.
  char addr[45];
  if (mainAccountAddress(addr)) {
    char line[64];
    snprintf(line, sizeof line, "SETUP> ADDR %s", addr);
    Serial.println(line);
  }
  return true;
}
RecoverySetup* gSetup = nullptr;
FreshPress gSetupBoot;
char gLine[96];
size_t gLineLen = 0;
constexpr int kBlueLed = 8;  // SuperMini's blue LED, lit when LOW

// ---- The lock (lock_state.h) ----
// kVault at boot = locked: the seed stays in flash, encrypted, and is not loaded into RAM.
// Unlocking (USB lines below, or the E0 50 command over Bluetooth) opens it into RAM for
// the chosen time (default 5 minutes) after the last signature; locking wipes the RAM copy. A board that still has
// a plain seed (kPlain) is an open wallet until SETPASS locks it.

void lockSay(const char* what) { Serial.printf("LOCK> %s\n", what); }

void lockNow(const char* why) {
  if (seedState() != SeedState::kVault) return;  // no vault = nothing to lock back into
  clearSeed();
  gLocked = true;
  gAutoLock.close();
  Serial.printf("LOCK> locked (%s)\n", why);
}

// 0 ok, 1 wrong, 2 wiped, 3 no memory, 4 no vault. Never prints the passphrase.
int lockUnlock(const char* pass, size_t) {
  uint8_t seed[64];
  UnlockResult r = unlockVault(pass, seed);
  if (r == UnlockResult::kOk) {
    setSeed(seed);
    gLocked = false;
    openAutoLock();
  }
  wipe(seed, sizeof seed);  // keys.cpp keeps its own copy
  switch (r) {
    case UnlockResult::kOk: lockSay("unlocked"); return 0;
    case UnlockResult::kWrongPin:
      Serial.printf("LOCK> wrong passphrase, %d tries left\n", triesLeft());
      return 1;
    case UnlockResult::kWiped:
      clearSeed();
      gLocked = false;
      gSetup->setWalletExists(false);  // a new setup may start now
      lockSay("wrong too many times: the board is erased. Restore with your 24 words");
      return 2;
    case UnlockResult::kNoMemory: lockSay("not enough memory right now, try again"); return 3;
    default: return 4;
  }
}

const LockHooks kLockHooks = {
    [] { return gLocked; },
    lockUnlock,
    [] { lockNow("asked to"); },
    [] { gAutoLock.used(millis()); },
    [] { return triesLeft(); },
    currentAutoLockMinutes,
    [](uint8_t minutes) {
      if (!storeAutoLockMinutes(minutes)) return false;
      gAutoLock.setIdleMs(autoLockMs(minutes));
      gAutoLock.used(millis());  // choosing it counts as use
      return true;
    },
};

// One typed line from the computer. Lines look like "UNLOCK my passphrase words".
// Returns true if it was a lock command (so the setup code never sees it).
bool lockLine(const char* line) {
  if (strncmp(line, "SETUP", 5) == 0 && (line[5] == 0 || line[5] == ' ')) {
    // "SETUP <passphrase>": the passphrase that will lock the new wallet. Without one, no setup.
    const char* pass = line[5] == ' ' ? line + 6 : "";
    if (!c3PassphraseAllowed(pass)) {
      Serial.println("SETUP> ERR choose a passphrase first: 8 to 64 letters, digits, spaces or symbols");
    } else {
      strncpy(gSetupPass, pass, sizeof gSetupPass - 1);
      gSetupPass[sizeof gSetupPass - 1] = 0;
      gSetup->onLine("SETUP", millis());
      if (!gSetup->busy()) wipe(gSetupPass, sizeof gSetupPass);  // refused, e.g. a wallet exists
    }
    return true;
  }
  if (strncmp(line, "UNLOCK ", 7) == 0) {
    if (!gLocked) lockSay("already unlocked");
    else if (!c3PassphraseAllowed(line + 7)) lockSay("not allowed (8 to 64 letters, digits, spaces, symbols)");
    else lockUnlock(line + 7, strlen(line + 7));
    return true;
  }
  if (strcmp(line, "LOCK") == 0) {
    if (seedState() == SeedState::kVault) lockNow("asked to");
    else lockSay("nothing to lock: no passphrase set yet");
    return true;
  }
  if (strncmp(line, "AUTOLOCK", 8) == 0 && (line[8] == 0 || line[8] == ' ')) {
    if (gLocked) {
      lockSay("unlock first");
    } else if (line[8] == ' ') {
      int m = atoi(line + 9);
      if (m < 1 || m > 255 || !autoLockMinutesAllowed((uint8_t)m)) {
        lockSay("choose 1, 2, 5 or 10 minutes");
      } else if (!storeAutoLockMinutes((uint8_t)m)) {
        lockSay("could not save, nothing changed");
      } else {
        gAutoLock.setIdleMs(autoLockMs((uint8_t)m));
        gAutoLock.used(millis());
        Serial.printf("LOCK> autolock=%d minutes\n", m);
      }
    } else {
      Serial.printf("LOCK> autolock=%d minutes\n", currentAutoLockMinutes());
    }
    return true;
  }
  if (strcmp(line, "STATUS") == 0) {
    SeedState st = seedState();
    Serial.printf("LOCK> state=%s tries_left=%d\n",
                  st == SeedState::kVault ? (gLocked ? "locked" : "unlocked")
                  : st == SeedState::kPlain ? "open-wallet-no-passphrase" : "no-wallet",
                  triesLeft());
    return true;
  }
  if (strncmp(line, "SETPASS ", 8) == 0) {
    if (seedState() != SeedState::kPlain) {
      lockSay("SETPASS only works on a wallet with no passphrase yet");
    } else if (!c3PassphraseAllowed(line + 8)) {
      lockSay("not allowed (8 to 64 letters, digits, spaces, symbols)");
    } else {
      uint8_t seed[64];
      bool ok = loadPlainSeed(seed) && saveVault(seed, line + 8);
      if (ok) {
        setSeed(seed);
        gLocked = false;
        openAutoLock();
      }
      wipe(seed, sizeof seed);
      lockSay(ok ? "passphrase set. The wallet is unlocked now and locks itself later"
                 : "could not set the passphrase, nothing changed");
    }
    return true;
  }
  return false;
}

void factoryReset() {
  Serial.println("!!! factory reset: erasing the key and all paired phones");
  // The seed lives in its own partition (signer_store.h), so wipe that first, then the rest.
  wipeEverything();
  // Erases the whole settings area, so the old key is not left behind in flash.
  if (nvs_flash_erase() != ESP_OK) Serial.println("!!! erase failed");
  ESP.restart();  // the next start makes a new key
}
#endif

#ifdef BLEND_C3
// Unlocking runs Argon2 and the Ed25519 code from loop(): measured on the board, the default
// 8 KB left only ~1.3 KB spare after one unlock. There is plenty of heap, so give it 12 KB.
SET_LOOP_TASK_STACK_SIZE(12 * 1024);
#endif

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("=== Sigly: Solana signer ===");
#ifdef FALCON_SELFTEST
  falconSelfTest();
#endif
  
#ifdef BLEND_CYD
  SiglyMode mode = modeAtBoot();
  // The very first start (no PIN vault yet) goes to the Signer: that's where you create or
  // restore your wallet, and the Dashboard has no address to show before that.
  if (seedState() != SeedState::kVault) mode = SiglyMode::kSigner;
  gDashboard = mode == SiglyMode::kDashboard;
  Serial.printf("mode: %s\n", gDashboard ? "Dashboard (Wi-Fi, keys locked)" : "Signer (Bluetooth)");
  if (gDashboard) {
    // No Bluetooth in this mode, ever: hand its reserved memory back (until the next
    // restart) so Wi-Fi and HTTPS have more room. The seed is never loaded.
    esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
    uiBegin(DEVICE_NAME);  // screen + boot animation
    dashUiBegin();
    return;
  }
  setApprovalCallback(uiApprove);  // signing asks the touchscreen: press and hold
  setSignedCallback(uiShowSignature);  // and the receipt shows the signature
  setVaultApprovalCallback(uiApproveVault);  // vault requests: their own screen
  setVaultSignedCallback(uiVaultSigned);     // ...and their own receipt
  setFalconWaitHook(uiFalconTick);           // spin the ring while Falcon does its maths
  setPqApprovalCallback(uiApprovePq);        // post-quantum (ML-DSA-44): its own screen
  setPqSignedCallback(uiVaultSigned);        // ...and the same receipt as a vault request
  setMlDsaWaitHook(uiFalconTick);
  uiBegin(DEVICE_NAME);
#else
  setApprovalCallback(waitForApproval);  // no screen: signing asks the BOOT button
  setVaultApprovalCallback(waitForApproval);
  pinMode(kBlueLed, OUTPUT);
  digitalWrite(kBlueLed, HIGH);  // off
#endif
  pqRecipeBegin();  // which post-quantum key recipe E0 42/43 use (Settings, default Sigly)
  bleTransportBegin(DEVICE_NAME);

  // After Bluetooth is on, so the random generator has radio noise to work with.
#ifdef BLEND_CYD
  uiStartLocked();  // PIN screen; the seed is loaded once you unlock
#else
  // C3: no screen to type a PIN on, so the seed stays unlocked in flash (but see
  // sigly_c3_partitions.csv: flash encryption can lock it). A board with no wallet makes
  // one only when you run the USB setup (c3_setup.h), so you get 24 recovery words.
  SeedState st = seedState();
  static RecoverySetup setup(SetupHooks{setupSay, setupRandom, setupSave, nullptr},
                             st != SeedState::kNone);
  gSetup = &setup;
  setLockHooks(&kLockHooks);
  if (st == SeedState::kVault) {
    // Locked. Never call loadOrCreateSeed() here: it would make a second, plain seed.
    gLocked = true;
    lockSay("locked. Unlock over USB (scripts/c3_lock.py) or from a phone that is already paired");
  } else if (st == SeedState::kPlain) {
    lockSay("WARNING: no passphrase set, anyone holding this board can sign. Run scripts/c3_lock.py setpass");
    uint8_t seed[64];
    if (loadOrCreateSeed(seed)) {
      setSeed(seed);
    } else {
      Serial.println("!!! no seed saved. All key requests refused.");
    }
    wipe(seed, sizeof seed);  // keys.cpp keeps its own copy
  } else {
    Serial.println("No wallet yet. Run scripts/c3_setup.py on a computer to make one.");
  }
#endif
}

// Every 15 s in the Signer: how much memory is left. This settles whether a post-quantum
// signer (Falcon-512, needs ~40 KB in one piece plus its key) can fit on the CYD.
//   free     = all unused memory right now
//   biggest  = the largest single piece (a big buffer needs one piece, not many small ones)
//   lowest   = the least "free" has ever been since start (the worst moment so far)
//   stack    = how close the main loop came to its 8 KB stack limit (bytes never used)
void memoryReport() {
  static uint32_t last = 0;
  if (millis() - last < 15000) return;
  last = millis();
  Serial.printf("mem: free %u, biggest %u, lowest %u, loop stack unused %u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                (unsigned)ESP.getMinFreeHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

void loop() {
#ifdef BLEND_CYD
  if (gDashboard) {
    dashUiService();
    delay(2);
    return;
  }
#endif
  bleTransportService();
#ifdef BLEND_CYD
  uiService();
#endif
#ifdef BLEND_C3
  bool down = bootButtonDown();
  uint32_t now = millis();
  gPairWindow.update(down, now);
  if (gReset.update(down, now)) factoryReset();
  // Fast blink = "press BOOT again to erase".
  digitalWrite(kBlueLed, gReset.isArmed(now) && (now / 100) % 2 ? LOW : HIGH);
  // A locked board pairs nobody: a thief holding it cannot connect a phone.
  bleSetPairing(gPairWindow.isOpen(millis()) && !gLocked);
  if (gAutoLock.due(now)) lockNow("idle");

  // USB setup: lines typed on the computer, and the BOOT press that confirms.
  while (Serial.available()) {
    int c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (gLineLen) {
        gLine[gLineLen] = 0;
        if (!lockLine(gLine)) gSetup->onLine(gLine, millis());
      }
      wipe(gLine, sizeof gLine);  // may have held a passphrase
      gLineLen = 0;
    } else if (gLineLen < sizeof gLine - 1) {
      gLine[gLineLen++] = (char)c;
    }
  }
  if (gSetupBoot.update(down, now) && gSetup->busy()) gSetup->onBoot(now);
  gSetup->tick(now);
  if (!gSetup->busy() && gSetupPass[0]) wipe(gSetupPass, sizeof gSetupPass);  // done, failed or timed out
  if (gSetup->busy()) digitalWrite(kBlueLed, (now / 500) % 2 ? LOW : HIGH);  // slow blink
  else if (gLocked && !gReset.isArmed(now)) digitalWrite(kBlueLed, now % 2000 < 100 ? LOW : HIGH);  // locked: short flash every 2 s
  else if (!gLocked && gPairWindow.isOpen(now) && !gReset.isArmed(now)) digitalWrite(kBlueLed, LOW);  // pairing window open: steady on
#endif
  memoryReport();

  const uint8_t* apdu;
  size_t len;
  if (bleTransportTakeApdu(&apdu, &len)) {
    if (len > 5 && apdu[1] == 0x43) {  // a post-quantum message part: its bytes would slow the timing
      Serial.printf("[%6lu ms] APDU <- (%u bytes): e0 43 %02x %02x ...\n", millis(), (unsigned)len,
                    apdu[2], apdu[3]);
    } else {
      if (isSecretApdu(apdu, len)) {
        Serial.printf("[%6lu ms] APDU <- (%u bytes, passphrase: not logged)\n", millis(),
                      (unsigned)len);
      } else {
        logHex("APDU <-", apdu, len);
      }
    }
#ifdef BLEND_C3
    // A paired phone is at work, so nobody else needs to get in.
    gPairWindow.close();
    bleSetPairing(false);
#endif
    // Most answers fit 900 bytes (the Falcon public key, 897 + 2 status bytes). The
    // post-quantum ones (up to 3,736 bytes) borrow that from the heap for this one answer.
    uint8_t small[900];
    size_t cap = apduResponseCapacity(apdu, len);
    uint8_t* response = cap > sizeof small ? (uint8_t*)malloc(cap) : small;
    if (response == nullptr) {
      Serial.println("!!! no memory for the answer");
      const uint8_t busy[2] = {0x6a, 0x84};  // "not enough memory space"
      bleTransportSend(busy, sizeof busy);
    } else {
      size_t n = handleApdu(apdu, len, response, cap > sizeof small ? cap : sizeof small);
      if (isSecretApdu(apdu, len)) wipe((void*)apdu, len);  // the passphrase must not linger in RAM
      if (n > sizeof small) {  // a full dump would block the serial port for ~2 s
        Serial.printf("[%6lu ms] APDU -> (%u bytes): ... %02x %02x\n", millis(), (unsigned)n,
                      response[n - 2], response[n - 1]);
      } else {
        logHex("APDU ->", response, n);
      }
      bleTransportSend(response, n);
      if (response != small) free(response);
    }
#ifdef BLEND_C3
    // loop() didn't watch the button while we waited for the approval press: a BOOT still
    // held from that press must not start a pairing hold.
    gPairWindow.resync(bootButtonDown());
    gReset.resync(bootButtonDown());
#endif
  }
  delay(2);
}
