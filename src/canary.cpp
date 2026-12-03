#include "canary.h"

#include <stdio.h>
#include <string.h>

namespace {

bool isBase58(char c) {
  // Base58 = digits and letters, minus the four that look alike: 0, O, I and l.
  return (c >= '1' && c <= '9') || (c >= 'A' && c <= 'Z' && c != 'I' && c != 'O') ||
         (c >= 'a' && c <= 'z' && c != 'l');
}

bool isSeparator(char c) { return c == ',' || c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

}  // namespace

bool canaryValidAddress(const char* s) {
  size_t n = strlen(s);
  if (n < 32 || n > 44) return false;
  for (size_t i = 0; i < n; i++) {
    if (!isBase58(s[i])) return false;
  }
  return true;
}

bool canaryParseList(const char* text, CanaryState* out) {
  CanaryState next;
  memset(&next, 0, sizeof next);
  const char* p = text;
  while (*p != '\0') {
    while (isSeparator(*p)) p++;
    if (*p == '\0') break;
    const char* start = p;
    while (*p != '\0' && !isSeparator(*p)) p++;
    size_t len = (size_t)(p - start);
    if (next.count == kCanaryMax || len > 44) return false;
    char word[45];
    memcpy(word, start, len);
    word[len] = '\0';
    if (!canaryValidAddress(word)) return false;
    bool dup = false;
    for (int i = 0; i < next.count; i++) dup = dup || strcmp(next.addr[i], word) == 0;
    if (!dup) strcpy(next.addr[next.count++], word);
  }
  *out = next;
  return true;
}

void canaryListText(const CanaryState& s, char* out, size_t cap) {
  if (cap == 0) return;
  out[0] = '\0';
  size_t n = 0;
  for (int i = 0; i < s.count && n < cap; i++) {
    n += snprintf(out + n, cap - n, "%s%s", i ? "\n" : "", s.addr[i]);
  }
}

size_t canaryBody(const CanaryState& s, char* out, size_t cap) {
  // dataSlice length 0: we only want lamports, not whatever data the account holds.
  int n = snprintf(out, cap, R"({"jsonrpc":"2.0","id":7,"method":"getMultipleAccounts","params":[[)");
  for (int i = 0; i < s.count && n > 0 && (size_t)n < cap; i++) {
    n += snprintf(out + n, cap - n, "%s\"%s\"", i ? "," : "", s.addr[i]);
  }
  if (n > 0 && (size_t)n < cap) {
    n += snprintf(out + n, cap - n,
                  R"(],{"encoding":"base64","dataSlice":{"offset":0,"length":0}}]})");
  }
  return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

bool canaryIsDrained(uint64_t baseline, uint64_t now) {
  // Never seen with money: nothing to drain.
  if (baseline == 0) return false;
  // Lost more than half of the most it ever held. A canary should never move at all, so any
  // drop is suspicious; half leaves room for tiny changes (rent, a dust fee) and still
  // catches a thief, who takes everything. An emptied account (closed) reads as 0.
  return now < baseline / 2;
}

int canaryApply(JsonVariantConst result, int net, CanaryState* s) {
  JsonArrayConst value = result["value"];
  if (net < 0 || net >= kCanaryNets || value.isNull() || value.size() != s->count) return -1;
  uint64_t* baseline = s->baseline[net];
  uint64_t* lamports = s->lamports[net];
  int tripped = 0;
  for (int i = 0; i < s->count; i++) {
    JsonVariantConst acct = value[i];
    // null = the account doesn't exist (never funded, or emptied and closed): 0 lamports.
    uint64_t now = acct.isNull() ? 0 : acct["lamports"].as<uint64_t>();
    lamports[i] = now;
    if (now > baseline[i]) baseline[i] = now;  // first sighting or a top-up
    if (!s->drained[i] && canaryIsDrained(baseline[i], now)) {
      s->drained[i] = true;
      tripped++;
    }
  }
  return tripped;
}

int canaryDrainedCount(const CanaryState& s) {
  int n = 0;
  for (int i = 0; i < s.count; i++) n += s.drained[i] ? 1 : 0;
  return n;
}

bool canaryAlarm(const CanaryState& s) {
  // One is enough: a canary has no innocent reason to lose its money. (With many canaries
  // run by strangers, a threshold like "3 in a week" would cut false alarms.)
  return canaryDrainedCount(s) >= 1;
}

void canaryAcknowledge(CanaryState* s) {
  for (int i = 0; i < s->count; i++) {
    if (!s->drained[i]) continue;
    s->drained[i] = false;
    // Accept the new balance on whichever network showed the drop.
    for (int n = 0; n < kCanaryNets; n++) {
      if (canaryIsDrained(s->baseline[n][i], s->lamports[n][i])) {
        s->baseline[n][i] = s->lamports[n][i];
      }
    }
  }
}
