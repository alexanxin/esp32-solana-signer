#include "ble_transport.h"

#include <NimBLEDevice.h>

#include "lock_state.h"
#include "log.h"

namespace {

// Nano X GATT layout, copied from @ledgerhq/devices (bluetoothSpec).
// Stax uses ...6004..., Flex ...3004..., Nano X ...0004... in the 3rd group.
constexpr const char* kServiceUuid = "13d63400-2c97-0004-0000-4c6564676572";
constexpr const char* kNotifyUuid = "13d63400-2c97-0004-0001-4c6564676572";
constexpr const char* kWriteUuid = "13d63400-2c97-0004-0002-4c6564676572";
constexpr const char* kWriteCmdUuid = "13d63400-2c97-0004-0003-4c6564676572";

constexpr uint8_t kTagApdu = 0x05;
constexpr uint8_t kTagMtu = 0x08;

// A Solana transaction is at most 1232 bytes; leave room for path + header.
constexpr size_t kMaxApdu = 1600;
constexpr size_t kMaxFrame = 255;  // the 0x08 answer is a single byte

NimBLECharacteristic* gNotify = nullptr;
volatile bool gConnected = false;  // set from the Bluetooth task, read from loop()
volatile uint16_t gFramePayload = 20;  // ATT MTU - 3; 20 until the phone negotiates more

uint8_t gRx[kMaxApdu];
size_t gRxExpected = 0;
size_t gRxGot = 0;
uint16_t gRxNextSeq = 0;
bool gRxSecret = false;  // the APDU being received carries a passphrase: never log it
volatile bool gApduReady = false;
volatile bool gMtuAsked = false;

#ifdef BLEND_C3
bool gPairingOpen = false;
#endif

// A pairing waiting for the human (set on the Bluetooth task, answered from loop()).
volatile bool gPairPending = false;
volatile uint32_t gPairCode = 0;
volatile uint16_t gPairHandle = 0;  // which connection asked

void resetRx() {
  gRxExpected = 0;
  gRxGot = 0;
  gRxNextSeq = 0;
  gRxSecret = false;
}

// Runs on the NimBLE task for every GATT write.
void onFrame(const uint8_t* d, size_t n) {
  // First frame of an APDU: frame header (tag, seq, length) is 5 bytes, then CLA INS...
  bool secret = gRxSecret;
  if (n >= 7 && d[0] == kTagApdu && d[1] == 0 && d[2] == 0) secret = isSecretApdu(d + 5, n - 5);
  if (secret) {
    Serial.printf("[%6lu ms] frame <- (%u bytes, passphrase: not logged)\n", millis(), (unsigned)n);
  } else {
    logHex("frame <-", d, n);
  }
  if (n == 0) return;

  if (d[0] == kTagMtu) {
    gMtuAsked = true;  // answered from loop(), not from inside the BLE callback
    return;
  }
  if (d[0] != kTagApdu || n < 3) {
    Serial.printf("  ignoring unknown tag 0x%02x\n", d[0]);
    return;
  }

  uint16_t seq = (d[1] << 8) | d[2];
  size_t offset = 3;
  if (seq == 0) {
    if (n < 5) return;
    resetRx();
    gRxSecret = secret;
    gRxExpected = (d[3] << 8) | d[4];
    offset = 5;
    if (gRxExpected > kMaxApdu) {
      Serial.printf("  APDU too big (%u), dropping\n", (unsigned)gRxExpected);
      resetRx();
      return;
    }
  } else if (seq != gRxNextSeq) {
    Serial.printf("  out-of-order frame %u (wanted %u), dropping\n", seq, gRxNextSeq);
    resetRx();
    return;
  }

  size_t take = n - offset;
  if (take > gRxExpected - gRxGot) take = gRxExpected - gRxGot;
  memcpy(gRx + gRxGot, d + offset, take);
  gRxGot += take;
  gRxNextSeq = seq + 1;
  if (gRxGot == gRxExpected) gApduReady = true;
}

class WriteCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
#ifdef BLEND_C3
    // Encrypted isn't enough: a phone refused pairing still has an encrypted link until
    // the disconnect lands. Only a bonded phone may talk.
    if (!info.isBonded()) return;
#else
    (void)info;
#endif
    NimBLEAttValue v = c->getValue();
    onFrame(v.data(), v.size());
  }
};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
    Serial.printf("connected: %s\n", info.getAddress().toString().c_str());
    gConnected = true;
    // Ask for encryption right away: a paired phone just encrypts again, a new one starts
    // pairing (and the code shows on both screens) before the wallet sends anything.
    NimBLEDevice::startSecurity(info.getConnHandle());
  }
  // Numeric comparison: both sides show `pin`. We wait for the human (blePairingAnswer).
  void onConfirmPassKey(NimBLEConnInfo& info, uint32_t pin) override {
    Serial.printf("pairing: does the phone show %06u?\n", (unsigned)pin);
    gPairHandle = info.getConnHandle();
    gPairCode = pin;
    gPairPending = true;
  }
  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    gPairPending = false;
    Serial.printf("pairing: %s\n", info.isEncrypted() ? "encrypted link" : "FAILED");
#ifdef BLEND_C3
    // With the window closed we don't offer to bond, so a new phone ends up unbonded.
    if (info.isEncrypted() && !info.isBonded()) {
      Serial.println("pairing: refused. To pair a new phone, hold BOOT for 3 s first");
      NimBLEDevice::getServer()->disconnect(info.getConnHandle());
    }
#endif
    if (!info.isEncrypted()) NimBLEDevice::getServer()->disconnect(info.getConnHandle());
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int reason) override {
    Serial.printf("disconnected, reason 0x%x\n", reason);
    gConnected = false;
    gPairPending = false;  // the phone gave up (or the pairing timed out)
    resetRx();
    gApduReady = false;
    gFramePayload = 20;
    NimBLEDevice::startAdvertising();
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo&) override {
    uint16_t payload = mtu - 3;
    gFramePayload = payload > kMaxFrame ? kMaxFrame : payload;
    Serial.printf("MTU %u -> %u bytes per frame\n", mtu, gFramePayload);
  }
};

WriteCallbacks gWriteCallbacks;
ServerCallbacks gServerCallbacks;

}  // namespace

void bleTransportBegin(const char* deviceName) {
  NimBLEDevice::init(deviceName);
  NimBLEDevice::setMTU(517);
#ifdef BLEND_C3
  // No screen: encrypted and remembered, but nothing to compare a code on. Bonding starts
  // off; bleSetPairing() turns it on for the pairing window.
  NimBLEDevice::setSecurityAuth(false, false, true);  // no bonding yet, no MITM, secure connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  constexpr uint32_t kWriteSecurity = NIMBLE_PROPERTY::WRITE_ENC;
#else
  // Screen + Yes/No: numeric comparison, the code shows on both sides.
  NimBLEDevice::setSecurityAuth(true, true, true);  // bonding, MITM protection, secure connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
  constexpr uint32_t kWriteSecurity = NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN;
#endif

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&gServerCallbacks);

  NimBLEService* svc = server->createService(kServiceUuid);
  gNotify = svc->createCharacteristic(kNotifyUuid, NIMBLE_PROPERTY::NOTIFY);
  // Writes only over a paired, encrypted link: an unpaired phone's write is refused.
  svc->createCharacteristic(kWriteUuid, NIMBLE_PROPERTY::WRITE | kWriteSecurity)
      ->setCallbacks(&gWriteCallbacks);
  svc->createCharacteristic(kWriteCmdUuid, NIMBLE_PROPERTY::WRITE_NR | kWriteSecurity)
      ->setCallbacks(&gWriteCallbacks);

  // A 128-bit UUID fills most of the 31-byte advert, so the name goes in the scan response.
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  NimBLEAdvertisementData advData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(kServiceUuid);
  NimBLEAdvertisementData scanData;
  scanData.setName(deviceName);
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->start();

  Serial.printf("advertising as \"%s\" with service %s\n", deviceName, kServiceUuid);
}

bool bleTransportTakeApdu(const uint8_t** apdu, size_t* len) {
  if (!gApduReady) return false;
  gApduReady = false;
  *apdu = gRx;
  *len = gRxExpected;
  return true;
}

void bleTransportSend(const uint8_t* data, size_t len) {
  uint8_t frame[kMaxFrame];
  uint16_t seq = 0;
  size_t offset = 0;
  do {
    size_t header = (seq == 0) ? 5 : 3;
    size_t take = len - offset;
    if (take > gFramePayload - header) take = gFramePayload - header;
    frame[0] = kTagApdu;
    frame[1] = seq >> 8;
    frame[2] = seq & 0xff;
    if (seq == 0) {
      frame[3] = len >> 8;
      frame[4] = len & 0xff;
    }
    memcpy(frame + header, data + offset, take);
    // notify(data, len) copies the frame into a send buffer now and fails
    // when the buffers are full. Plain notify() only marks the value as
    // changed and is read later, so the next setValue() overwrote frames
    // that were not sent yet: big answers (the 3,734-byte post-quantum
    // signature) arrived broken. Wait and retry, up to 2 s per frame.
    gNotify->setValue(frame, header + take);
    for (int tries = 0; !gNotify->notify(frame, header + take) && tries < 400; tries++) {
      if (!gConnected) return;
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (len < 900) logHex("frame ->", frame, header + take);  // big PQ answers: too slow to dump
    offset += take;
    seq++;
  } while (offset < len);
}

bool bleTransportConnected() { return gConnected; }

#ifdef BLEND_C3
void bleSetPairing(bool open) {
  if (open == gPairingOpen) return;
  gPairingOpen = open;
  NimBLEDevice::setSecurityAuth(open, false, true);  // bonding only while open
  Serial.println(open ? "pairing: window OPEN for 60 s, connect the new phone now"
                      : "pairing: window closed");
}
#endif

void bleTransportService() {
  if (!gMtuAsked) return;
  gMtuAsked = false;
  uint8_t answer[6] = {kTagMtu, 0, 0, 0, 0, (uint8_t)gFramePayload};
  gNotify->setValue(answer, sizeof answer);
  gNotify->notify();
  logHex("frame ->", answer, sizeof answer);
}

bool blePairingPending(uint32_t* code) {
  if (!gPairPending) return false;
  *code = gPairCode;
  return true;
}

void blePairingAnswer(bool accept) {
  if (!gPairPending) return;
  gPairPending = false;
  Serial.printf("pairing: %s\n", accept ? "accepted on the screen" : "rejected");
  NimBLEDevice::injectConfirmPasskey(NimBLEDevice::getServer()->getPeerInfoByHandle(gPairHandle), accept);
}
