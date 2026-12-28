#pragma once
// What the Receive QR code says. No screen or Arduino code in here, so the tests run on a computer.
//
// A plain address in a QR code is like a house number on a card: any app can read it, but a
// phone camera only shows text. "solana:<address>" is the same number written as a link, the
// way Solana Pay and wallet apps expect it: the camera offers to open a wallet, and the wallet
// fills in the address. We add nothing else (no amount, no token, no note): the QR must carry
// exactly what is printed under it, so people can compare the two.
#include <stdio.h>
#include <string.h>

// Writes "solana:<addr>" into out. Returns false (out = "") if it would not fit or the
// address is empty or has a character that a link cannot carry as-is.
inline bool receiveQrText(const char* addr, char* out, size_t cap) {
  if (!out || cap == 0) return false;
  out[0] = 0;
  if (!addr || !*addr) return false;
  for (const char* p = addr; *p; p++) {
    bool ok = (*p >= '1' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
    if (!ok) return false;  // Solana addresses are base58: letters and digits only
  }
  int n = snprintf(out, cap, "solana:%s", addr);
  if (n < 0 || (size_t)n >= cap) { out[0] = 0; return false; }
  return true;
}
