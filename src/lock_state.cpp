#include "lock_state.h"

#include <string.h>

#include "pin_vault.h"

bool c3PassphraseAllowed(const char* passphrase) {
  return passphrase != nullptr && pinAllowed(passphrase) && strlen(passphrase) >= kC3PassphraseMin;
}

bool isSecretApdu(const uint8_t* apdu, size_t len) {
  return len >= 2 && apdu[0] == 0xe0 && apdu[1] == 0x50;
}
