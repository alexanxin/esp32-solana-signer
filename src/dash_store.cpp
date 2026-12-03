#ifdef BLEND_CYD
#include "dash_store.h"

#include <Arduino.h>
#include <Preferences.h>  // key-value storage in flash ("NVS")
#include <nvs_flash.h>
#include <stdio.h>
#include <string.h>

namespace {
const char* kFolder = "dash";

// Two drawers. The small "nvs" drawer (20 KB) holds what you can't get back: the PIN vault,
// Wi-Fi, settings. The last portfolio, Activity, token list and canary state are big and
// change often, and NVS needs room for the old and new copy while it swaps them, so they
// filled the small drawer up ("NOT_ENOUGH_SPACE"). They now live in their own 128 KB
// "cache" drawer (sigly_partitions.csv). Losing the cache only costs one refresh.
const char* kCachePart = "cache";

// Opens the cache drawer once: on the first start after flashing, that flash area is still
// blank (or holds old SPIFFS bytes), so it gets formatted. Returns false on a board flashed
// with the old partition table: then the cache stays in the small drawer, as before.
bool cacheReady() {
  static int state = -1;  // -1 = not tried yet, 0 = no cache drawer, 1 = ready
  if (state >= 0) return state == 1;
  esp_err_t err = nvs_flash_init_partition(kCachePart);
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase_partition(kCachePart);  // only cached numbers live here: safe to wipe
    err = nvs_flash_init_partition(kCachePart);
  }
  state = err == ESP_OK ? 1 : 0;
  if (state == 0) {
    Serial.printf("dash: no cache partition (%s), using the small NVS\n", esp_err_to_name(err));
    return false;
  }
  // Opening the folder for writing once creates it, so the read-only opens that follow don't
  // log "nvs_open failed: NOT_FOUND" on the first start.
  Preferences fresh;
  if (fresh.begin(kFolder, false, kCachePart)) fresh.end();
  // Free the small drawer from the copies older firmware left there.
  Preferences old;
  if (old.begin(kFolder, false)) {
    for (const char* key : {"pf", "act", "tl", "tlat", "canary"}) {
      if (old.isKey(key)) old.remove(key);
    }
    old.end();
  }
  return true;
}

// The cache drawer if there is one, else the small one.
bool openCache(Preferences& prefs, bool readOnly) {
  return cacheReady() ? prefs.begin(kFolder, readOnly, kCachePart)
                      : prefs.begin(kFolder, readOnly);
}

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
  openCache(prefs, false);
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
  openCache(prefs, true);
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
  openCache(prefs, false);
  prefs.putBytes("pf", &saved, sizeof saved);
  prefs.end();
}
// Made on the heap for the moment it's needed: ~1.2 KB that would otherwise sit in DRAM.
bool dashLoadActivity(Activity* a, uint32_t* fetchedAt) {
  SavedActivity* saved = new SavedActivity();
  Preferences prefs;
  openCache(prefs, true);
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
  openCache(prefs, false);
  prefs.putBytes("act", saved, sizeof *saved);
  prefs.end();
  delete saved;
}

// Two parts, like a form and a notebook. The addresses you typed (the form) are saved as
// plain text in the small drawer: text never changes shape, so no firmware update can lose
// them. What Sigly has seen of them (the notebook: balances, trips) is a block of bytes in
// the cache drawer. If an update changed that block's shape, only the notebook starts over.
// The block is ~400 bytes, on the heap for the moment (DRAM is nearly full).
bool dashLoadCanaries(CanaryState* s) {
  char list[kCanaryMax * 46] = "";
  char vault[46] = "";
  Preferences form;
  if (form.begin(kFolder, true)) {
    if (form.isKey("cnl")) form.getString("cnl", list, sizeof list);
    if (form.isKey("cnv")) form.getString("cnv", vault, sizeof vault);
    form.end();
  }
  SavedCanaries* saved = new SavedCanaries();
  Preferences prefs;
  openCache(prefs, true);
  size_t n = prefs.isKey("canary") ? prefs.getBytes("canary", saved, sizeof *saved) : 0;
  prefs.end();
  bool ok = n == sizeof *saved && saved->size == sizeof(CanaryState) &&
            saved->s.count <= kCanaryMax;
  if (ok) {
    saved->s.vault[sizeof saved->s.vault - 1] = '\0';  // never trust flash to hold an ending zero
    for (int i = 0; i < kCanaryMax; i++) saved->s.addr[i][44] = '\0';
    char savedList[kCanaryMax * 46];
    canaryListText(saved->s, savedList, sizeof savedList);
    ok = strcmp(savedList, list) == 0 && strcmp(saved->s.vault, vault) == 0;
  }
  if (ok) {
    *s = saved->s;
  } else {
    // No notebook (or an old one): start one from the form. Baselines fill in on the next
    // refresh. A form that doesn't read back (it can't: it was checked when saved) = off.
    memset(s, 0, sizeof *s);
    if (!canaryParseList(list, s) || !canaryParseVault(vault, s)) memset(s, 0, sizeof *s);
    if (s->count > 0 || s->vault[0] != '\0') {
      Serial.printf("dash: canary memory restarted for %u canaries%s\n", (unsigned)s->count,
                    s->vault[0] != '\0' ? " + vault" : "");
    }
  }
  delete saved;
  return s->count > 0 || s->vault[0] != '\0';
}

// The notebook is written only when something lasting changes (a new list, a higher
// baseline, a trip, an acknowledgement), never on a quiet refresh: flash wears out. The form
// only when the addresses changed.
void dashSaveCanaries(const CanaryState& s) {
  char list[kCanaryMax * 46];
  canaryListText(s, list, sizeof list);
  char oldList[kCanaryMax * 46] = "";
  char oldVault[46] = "";
  Preferences form;
  if (form.begin(kFolder, false)) {
    if (form.isKey("cnl")) form.getString("cnl", oldList, sizeof oldList);
    if (form.isKey("cnv")) form.getString("cnv", oldVault, sizeof oldVault);
    if (strcmp(oldList, list) != 0) form.putString("cnl", list);
    if (strcmp(oldVault, s.vault) != 0) form.putString("cnv", s.vault);
    form.end();
  }
  SavedCanaries* saved = new SavedCanaries();
  saved->size = sizeof(CanaryState);
  saved->s = s;
  Preferences prefs;
  openCache(prefs, false);
  prefs.putBytes("canary", saved, sizeof *saved);
  prefs.end();
  delete saved;
}

int dashLoadTokenList(ListedToken* out, int cap, uint32_t* savedAt) {
  Preferences prefs;
  openCache(prefs, true);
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
  openCache(prefs, false);
  prefs.putBytes("tl", list, sizeof(ListedToken) * count);
  prefs.putUInt("tlat", savedAt);
  prefs.end();
}
#endif  // BLEND_CYD
