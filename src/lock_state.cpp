#include "lock_state.h"

#include <string.h>

#include "pin_vault.h"

bool c3PassphraseAllowed(const char* passphrase) {
  return passphrase != nullptr && pinAllowed(passphrase) && strlen(passphrase) >= kC3PassphraseMin;
}

bool isSecretApdu(const uint8_t* apdu, size_t len) {
  return len >= 2 && apdu[0] == 0xe0 && apdu[1] == 0x50;
}

bool autoLockMinutesAllowed(uint8_t minutes) {
  for (uint8_t m : kC3AutoLockChoices)
    if (m == minutes) return true;
  return false;
}

uint32_t autoLockMs(uint8_t storedMinutes) {
  uint8_t m = autoLockMinutesAllowed(storedMinutes) ? storedMinutes : kC3AutoLockDefaultMin;
  return (uint32_t)m * 60000UL;
}
