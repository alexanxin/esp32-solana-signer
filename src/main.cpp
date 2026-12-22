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
#endif

// Name shown in the phone's Bluetooth scan. Deliberately not "Ledger".
const char* DEVICE_NAME = "Sigly";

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
bool setupSave(const uint8_t seed[64], void*) {
  if (!savePlainSeed(seed)) return false;
  setSeed(seed);  // signing works right away
  return true;
}
RecoverySetup* gSetup = nullptr;
FreshPress gSetupBoot;
char gLine[96];
size_t gLineLen = 0;
constexpr int kBlueLed = 8;  // SuperMini's blue LED, lit when LOW

void factoryReset() {
  Serial.println("!!! factory reset: erasing the key and all paired phones");
  // The seed lives in its own partition (signer_store.h), so wipe that first, then the rest.
  wipeEverything();
  // Erases the whole settings area, so the old key is not left behind in flash.
  if (nvs_flash_erase() != ESP_OK) Serial.println("!!! erase failed");
  ESP.restart();  // the next start makes a new key
}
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
  static RecoverySetup setup(SetupHooks{setupSay, setupRandom, setupSave, nullptr},
                             seedState() != SeedState::kNone);
  gSetup = &setup;
  if (seedState() != SeedState::kNone) {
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
  bleSetPairing(gPairWindow.isOpen(millis()));

  // USB setup: lines typed on the computer, and the BOOT press that confirms.
  while (Serial.available()) {
    int c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (gLineLen) {
        gLine[gLineLen] = 0;
        gSetup->onLine(gLine, millis());
      }
      gLineLen = 0;
    } else if (gLineLen < sizeof gLine - 1) {
      gLine[gLineLen++] = (char)c;
    }
  }
  if (gSetupBoot.update(down, now) && gSetup->busy()) gSetup->onBoot(now);
  gSetup->tick(now);
  if (gSetup->busy()) digitalWrite(kBlueLed, (now / 500) % 2 ? LOW : HIGH);  // slow blink
#endif
  memoryReport();

  const uint8_t* apdu;
  size_t len;
  if (bleTransportTakeApdu(&apdu, &len)) {
    if (len > 5 && apdu[1] == 0x43) {  // a post-quantum message part: its bytes would slow the timing
      Serial.printf("[%6lu ms] APDU <- (%u bytes): e0 43 %02x %02x ...\n", millis(), (unsigned)len,
                    apdu[2], apdu[3]);
    } else {
      logHex("APDU <-", apdu, len);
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
