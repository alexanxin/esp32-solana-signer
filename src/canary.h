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

struct CanaryState {
  uint8_t count;                    // how many canaries are watched (0 = alarm off)
  char addr[kCanaryMax][45];        // base58 addresses
  uint64_t baseline[kCanaryMax];    // the most lamports ever seen (0 = not seen yet)
  uint64_t lamports[kCanaryMax];    // the latest balance
  bool drained[kCanaryMax];         // tripped; stays tripped until you acknowledge it
};

// Is `s` shaped like a Solana address (32-44 base58 characters)? Only the shape: a typo
// that is still valid base58 passes, so the setup page shows what was saved.
bool canaryValidAddress(const char* s);

// Reads a list from the setup page: addresses separated by commas, spaces or new lines.
// Fills out->count and out->addr, clears everything else. Returns false (and leaves *out
// unchanged) if any entry isn't an address or there are more than kCanaryMax.
bool canaryParseList(const char* text, CanaryState* out);

// The list back as text, one per line (for the setup page).
void canaryListText(const CanaryState& s, char* out, size_t cap);

// The getMultipleAccounts request for all canaries (only balances: no account data).
// Returns the length written, 0 if it didn't fit.
size_t canaryBody(const CanaryState& s, char* out, size_t cap);

// Applies the answer's "result" ({"context":..,"value":[{..}|null, ...]}): records each
// balance, raises baselines (a top-up is fine), trips canaries that look drained.
// Returns how many canaries tripped in THIS answer (0 = none new), or -1 if the answer
// doesn't have the expected shape (nothing changed then).
int canaryApply(JsonVariantConst result, CanaryState* s);

// The rule for "drained", given the most ever seen and the balance now.
bool canaryIsDrained(uint64_t baseline, uint64_t now);

// How many canaries are tripped right now, and whether that sounds the alarm.
int canaryDrainedCount(const CanaryState& s);
bool canaryAlarm(const CanaryState& s);

// "I've seen it": a tripped canary is accepted at its new balance and un-tripped. One that
// was emptied has nothing left to lose, so it can't trip again (its job is done).
void canaryAcknowledge(CanaryState* s);
