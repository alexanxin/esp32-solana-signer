#pragma once
// The canary alarm: Dashboard mode watches a few "canary" accounts and sounds the alarm
// (red light, full-screen warning) when one is drained.
//
// Why: a canary is an account whose key nobody should be able to use. Either no key is
// known at all (a hash-derived address), or it sits with someone who would never spend it.
// If its money moves anyway, the likeliest reason is that the math behind the key (Ed25519,
// later Falcon) has been broken. That is the moment to rescue your savings, and a desk
// device that checks every few minutes notices before you do.
//
// Plain C++ (no Arduino, no Wi-Fi) so it is tested on the computer: pio test -e native.
// One standard RPC call per refresh: getMultipleAccounts for all canaries at once.
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

constexpr int kCanaryMax = 4;  // what the setup page accepts (one RPC call, a few bytes each)

// Mainnet and devnet are two separate worlds: the same address can hold money on one and
// nothing on the other. So each network keeps its own memory ([0] mainnet, [1] devnet), and
// switching networks in Settings never looks like a drain.
constexpr int kCanaryNets = 2;

struct CanaryState {
  uint8_t count;                                // how many canaries are watched (0 = off)
  char addr[kCanaryMax][45];                    // base58 addresses
  uint64_t baseline[kCanaryNets][kCanaryMax];   // the most lamports ever seen (0 = not yet)
  uint64_t lamports[kCanaryNets][kCanaryMax];   // the latest balance
  bool drained[kCanaryMax];  // tripped (on either network); stays until you acknowledge it

  // Your Fortress vault (programs/fortress), watched in the same call. Its own canaries are
  // secrets, not accounts: whoever reveals one freezes the vault on-chain. So "frozen" means
  // someone found one of your hiding places, and only the paper rescue key works now.
  char vault[45];      // the vault's address ("" = not watched)
  uint8_t vaultSeen;   // last answer: 0 not found / not a vault, 1 open, 2 frozen
  bool vaultFrozen;    // the alarm: seen frozen, not acknowledged yet
  bool vaultAcked;     // you've seen it frozen; it stays frozen for good, so don't ring again
};

// The Fortress program (devnet). A vault account is owned by it; anything else is ignored.
constexpr const char* kFortressProgram = "AKguAFFfDW3NraQyNhrRNjeneQcL5cLPzZFS1VWABG37";

// Is `s` shaped like a Solana address (32-44 base58 characters)? Only the shape: a typo
// that is still valid base58 passes, so the setup page shows what was saved.
bool canaryValidAddress(const char* s);

// Reads a list from the setup page: addresses separated by commas, spaces or new lines.
// Fills out->count and out->addr, clears everything else. Returns false (and leaves *out
// unchanged) if any entry isn't an address or there are more than kCanaryMax.
bool canaryParseList(const char* text, CanaryState* out);

// Reads the vault field from the setup page: one address or empty (= not watched). Returns
// false (and leaves *out unchanged) if it isn't an address. A new address starts fresh.
bool canaryParseVault(const char* text, CanaryState* out);

// The list back as text, one per line (for the setup page).
void canaryListText(const CanaryState& s, char* out, size_t cap);

// The getMultipleAccounts request for all canaries, plus the vault last if there is one.
// Asks only for bytes 88..187 of each account's data: the vault's "frozen" (88) and "set up"
// (186) bytes. For the canaries only the balance is used.
// Returns the length written, 0 if it didn't fit.
size_t canaryBody(const CanaryState& s, char* out, size_t cap);

// Applies the answer's "result" ({"context":..,"value":[{..}|null, ...]}) from network
// `net` (0 mainnet, 1 devnet): records each balance, raises that network's baselines (a
// top-up is fine), trips canaries that look drained, and a vault that is frozen.
// Returns how many alarms tripped in THIS answer (0 = none new), or -1 if the answer
// doesn't have the expected shape (nothing changed then).
int canaryApply(JsonVariantConst result, int net, CanaryState* s);

// The rule for "drained", given the most ever seen and the balance now.
bool canaryIsDrained(uint64_t baseline, uint64_t now);

// How many canaries are tripped right now (the vault not counted), and whether anything
// (a canary or the vault) sounds the alarm.
int canaryDrainedCount(const CanaryState& s);
bool canaryAlarm(const CanaryState& s);

// "I've seen it": a tripped canary is accepted at its new balance and un-tripped. One that
// was emptied has nothing left to lose, so it can't trip again (its job is done). A frozen
// vault stays frozen, so it doesn't ring again either.
void canaryAcknowledge(CanaryState* s);
