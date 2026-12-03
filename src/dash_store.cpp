#ifdef BLEND_CYD
#include "dash_store.h"

#include <Preferences.h>  // key-value storage in flash ("NVS")
#include <stdio.h>
#include <string.h>

namespace {
const char* kFolder = "dash";

// A saved Portfolio is a copy of the struct's bytes. If a later firmware changes the struct,
// old bytes would be read wrongly, so we save its size too and ignore a size that differs.
struct SavedPortfolio {
  uint32_t size;
  uint32_t fetchedAt;
  Portfolio p;
};
struct SavedActivity {
  uint32_t size;
  uint32_t fetchedAt;
  Activity a;
};
struct SavedCanaries {
  uint32_t size;
  CanaryState s;
};
}  // namespace

// "addr" for Account 1 (the key it always had), "addr2" and "addr3" for the others.
static void addressKey(uint8_t account, char key[8]) {
  if (account <= 1) strcpy(key, "addr");
  else snprintf(key, 8, "addr%u", (unsigned)account);
}

bool dashAddress(char out[45], uint8_t account) {
  char key[8];
  addressKey(account, key);
  out[0] = '\0';
  Preferences prefs;
  prefs.begin(kFolder, true);  // true = read only
  size_t n = prefs.isKey(key) ? prefs.getString(key, out, 45) : 0;
  prefs.end();
  return n > 1 && out[0] != '\0';
}

void dashForgetCache() {
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.remove("pf");
  prefs.remove("act");
  prefs.end();
}

void dashSetAddress(const char* addr, uint8_t account) {
  char now[45] = "";
  if (dashAddress(now, account) && strcmp(now, addr) == 0) return;
  char key[8];
  addressKey(account, key);
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putString(key, addr);
  prefs.end();
  // Account 1 changed = another wallet (new words): the cached numbers are no use any more.
  // (Accounts 2 and 3 appear for the first time after this update: nothing to forget then.)
  if (account == 1) dashForgetCache();
}

bool dashLoadSetup(DashSetup* out) {
  memset(out, 0, sizeof *out);
  Preferences prefs;
  prefs.begin(kFolder, true);
  prefs.getString("ssid", out->ssid, sizeof out->ssid);
  prefs.getString("pass", out->pass, sizeof out->pass);
  prefs.getString("tz", out->tz, sizeof out->tz);
  prefs.getString("rpc", out->rpcUrl, sizeof out->rpcUrl);  // the key from before mainnet
  if (prefs.isKey("rpcm")) {
    prefs.getString("rpcm", out->rpcMain, sizeof out->rpcMain);
  } else {
    // Set up before mainnet existed: a Helius devnet URL's key works on mainnet too, so
    // start with that (the setup page shows it and you can change it).
    const char* kDevHelius = "https://devnet.helius-rpc.com";
    size_t n = strlen(kDevHelius);
    if (strncmp(out->rpcUrl, kDevHelius, n) == 0) {
      snprintf(out->rpcMain, sizeof out->rpcMain, "https://mainnet.helius-rpc.com%s", out->rpcUrl + n);
    }
  }
  out->devnet = prefs.getBool("devnet", true);  // Sigly was devnet-only before this setting
  if (prefs.isKey("watch")) prefs.getString("watch", out->watch, sizeof out->watch);
  out->euro = prefs.getBool("euro", false);
  out->hideUnder = prefs.getUChar("hide", 0);
  out->refreshMin = prefs.getUChar("every", 2);
  out->account = prefs.getUChar("acct", 1);
  if (prefs.isKey("mym")) prefs.getString("mym", out->myMints, sizeof out->myMints);
  if (prefs.isKey("xh")) prefs.getString("xh", out->xHandle, sizeof out->xHandle);
  out->companion = prefs.getBool("jup", false);
  prefs.end();
  if (out->refreshMin != 1 && out->refreshMin != 5) out->refreshMin = 2;
  if (out->account < 1 || out->account > kDashAccounts) out->account = 1;
  if (out->tz[0] == '\0') strcpy(out->tz, "CET-1CEST,M3.5.0,M10.5.0/3");  // Central Europe
  return out->ssid[0] != '\0';
}

void dashSaveSetup(const DashSetup& s) {
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putString("ssid", s.ssid);
  prefs.putString("pass", s.pass);
  prefs.putString("tz", s.tz);
  prefs.putString("rpc", s.rpcUrl);
  prefs.putString("rpcm", s.rpcMain);
  prefs.putBool("devnet", s.devnet);
  prefs.putString("watch", s.watch);
  prefs.putBool("euro", s.euro);
  prefs.putUChar("hide", s.hideUnder);
  prefs.putUChar("every", s.refreshMin);
  prefs.putUChar("acct", s.account);
  prefs.putString("mym", s.myMints);
  prefs.putString("xh", s.xHandle);
  prefs.putBool("jup", s.companion);
  prefs.end();
}

void dashRequestSetup() {
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putBool("setupReq", true);
  prefs.end();
}

bool dashTakeSetupRequest() {
  Preferences prefs;
  prefs.begin(kFolder, false);
  bool req = prefs.getBool("setupReq", false);
  if (req) prefs.remove("setupReq");
  prefs.end();
  return req;
}

bool dashLoadPortfolio(Portfolio* p, uint32_t* fetchedAt) {
  static SavedPortfolio saved;  // static: 2 KB is too much for the stack
  Preferences prefs;
  prefs.begin(kFolder, true);
  size_t n = prefs.isKey("pf") ? prefs.getBytes("pf", &saved, sizeof saved) : 0;
  prefs.end();
  if (n != sizeof saved || saved.size != sizeof(Portfolio)) return false;
  *p = saved.p;
  *fetchedAt = saved.fetchedAt;
  return true;
}

void dashSavePortfolio(const Portfolio& p, uint32_t fetchedAt) {
  static SavedPortfolio saved;
  saved.size = sizeof(Portfolio);
  saved.fetchedAt = fetchedAt;
  saved.p = p;
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putBytes("pf", &saved, sizeof saved);
  prefs.end();
}
// Made on the heap for the moment it's needed: ~1.2 KB that would otherwise sit in DRAM.
bool dashLoadActivity(Activity* a, uint32_t* fetchedAt) {
  SavedActivity* saved = new SavedActivity();
  Preferences prefs;
  prefs.begin(kFolder, true);
  // isKey first: getBytes() logs an error for a key that isn't there yet (first start).
  size_t n = prefs.isKey("act") ? prefs.getBytes("act", saved, sizeof *saved) : 0;
  prefs.end();
  bool ok = n == sizeof *saved && saved->size == sizeof(Activity);
  if (ok) {
    *a = saved->a;
    *fetchedAt = saved->fetchedAt;
  }
  delete saved;
  return ok;
}

void dashSaveActivity(const Activity& a, uint32_t fetchedAt) {
  SavedActivity* saved = new SavedActivity();
  saved->size = sizeof(Activity);
  saved->fetchedAt = fetchedAt;
  saved->a = a;
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putBytes("act", saved, sizeof *saved);
  prefs.end();
  delete saved;
}

// ~300 bytes, on the heap for the moment (DRAM is nearly full).
bool dashLoadCanaries(CanaryState* s) {
  SavedCanaries* saved = new SavedCanaries();
  Preferences prefs;
  prefs.begin(kFolder, true);
  size_t n = prefs.isKey("canary") ? prefs.getBytes("canary", saved, sizeof *saved) : 0;
  prefs.end();
  bool ok = n == sizeof *saved && saved->size == sizeof(CanaryState) &&
            saved->s.count <= kCanaryMax;
  if (ok) *s = saved->s;
  else memset(s, 0, sizeof *s);
  delete saved;
  return ok;
}

// Written only when something lasting changes (a new list, a higher baseline, a trip, an
// acknowledgement), never on a quiet refresh: flash wears out.
void dashSaveCanaries(const CanaryState& s) {
  SavedCanaries* saved = new SavedCanaries();
  saved->size = sizeof(CanaryState);
  saved->s = s;
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putBytes("canary", saved, sizeof *saved);
  prefs.end();
  delete saved;
}

int dashLoadTokenList(ListedToken* out, int cap, uint32_t* savedAt) {
  Preferences prefs;
  prefs.begin(kFolder, true);
  size_t n = prefs.isKey("tl") ? prefs.getBytes("tl", out, sizeof(ListedToken) * cap) : 0;
  *savedAt = prefs.getUInt("tlat", 0);
  prefs.end();
  int count = (int)(n / sizeof(ListedToken));
  for (int i = 0; i < count; i++) {  // never trust flash to hold an ending zero
    out[i].mint[sizeof out[i].mint - 1] = '\0';
    out[i].symbol[sizeof out[i].symbol - 1] = '\0';
  }
  return count;
}

void dashSaveTokenList(const ListedToken* list, int count, uint32_t savedAt) {
  Preferences prefs;
  prefs.begin(kFolder, false);
  prefs.putBytes("tl", list, sizeof(ListedToken) * count);
  prefs.putUInt("tlat", savedAt);
  prefs.end();
}
#endif  // BLEND_CYD
