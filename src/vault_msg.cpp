#include "vault_msg.h"

#include <string.h>

namespace {

uint64_t readU64(const uint8_t* p) {  // little-endian: smallest byte first
  uint64_t v = 0;
  for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
  return v;
}

}  // namespace

bool parseVaultMessage(const uint8_t* m, size_t len, VaultRequest* out) {
  if (m == nullptr || len != kVaultMessageSize) return false;
  struct { const char* tag; VaultRequest::Kind kind; } kinds[] = {
      {"fortress-spend", VaultRequest::kSpend},
      {"fortress-cnclr", VaultRequest::kStopRescue},
      {"fortress-rskey", VaultRequest::kNewRescueKey},
      {"fortress-close", VaultRequest::kClose},
      {"fortress-cancl", VaultRequest::kCancel},
      {"fortress-canry", VaultRequest::kAddCanary},
      {"fortress-rlink", VaultRequest::kLinkBackup},
  };
  for (const auto& k : kinds) {
    if (memcmp(m, k.tag, 14) != 0) continue;
    out->kind = k.kind;
    memcpy(out->vault, m + 14, 32);
    memcpy(out->to, m + 46, 32);
    out->lamports = readU64(m + 78);
    out->counter = readU64(m + 86);
    // Only a spend (and the cancel that names it) carries an amount; the vault signs 0 for
    // the others. Anything else is odd.
    bool hasAmount = k.kind == VaultRequest::kSpend || k.kind == VaultRequest::kCancel;
    if (!hasAmount && out->lamports != 0) return false;
    return true;
  }
  return false;
}
