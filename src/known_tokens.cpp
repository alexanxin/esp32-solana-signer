#include "known_tokens.h"

#include <string.h>
#include <strings.h>  // strcasecmp

namespace {
struct KnownToken {
  const char* mint;
  const char* symbol;
  uint8_t decimals;  // 1 USDC = 1,000,000 units -> 6
};
// Well-known mainnet tokens, so the screen says "USDC" instead of "EPjF...". Anything else
// shows its short mint: we'd rather show an honest address than a name a scammer picked.
const KnownToken kKnown[] = {
    {"So11111111111111111111111111111111111111112", "wSOL", 9},
    {"EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v", "USDC", 6},
    {"Es9vMFrzaCERmJfrF4H2FYD4KCoNkY11McCe8BenwNYB", "USDT", 6},
    {"JUPyiwrYJFskUPiHa7hkeR8VUtAeFoSYbKedZNsDvCN", "JUP", 6},
    {"DezXAZ8z7PnrnRJjz3wXBoRgixCa6xjnB7YaB1pPB263", "BONK", 5},
    {"HZ1JovNiVvGrGNiiYvEozEVgZ58xaU3RKwX8eACQBCt3", "PYTH", 6},
    {"J1toso1uCk3RLmjorhTtrVwY9HJ7X8V9yYac6Y7kGCPn", "JitoSOL", 9},
    {"mSoLzYCxHdYgdzU16g5QSh3i5K3z3KZK7ytfqcJm7So", "mSOL", 9},
    {"bSo13r4TkiE4KumL71LsHTPpL2euBYLFx6h9HP3piy1", "bSOL", 9},
    {"EKpQGSJtjMFqKZ9KQanSqYXRcF8fBopzLHYxdM65zcjm", "WIF", 6},
    {"4k3Dyjzvzp8eMZWUXbBCjEvwSkkk59S5iCNLY3QrkX6R", "RAY", 6},
    {"jtojtomepa8beP8AuQc6eXt5FriJwfFMwQx2v2f9mCL", "JTO", 9},
    {"7vfCXTUXx5WJV5JADk17DUJ4ksgau7utNKj4b963voxs", "ETH", 8},
    {"cbbtcf3aa214zXHbiAZQwf4122FBYbraNdFqgw4iMij", "BTC", 8},
    {"HzwqbKZw8HxMN6bF2yFZNrht3c2iXXzpKcFu7uBEDKtr", "EURC", 6},
    {"4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU", "USDC", 6},  // Circle's devnet USDC
};
}  // namespace

constexpr size_t kKnownCount = sizeof kKnown / sizeof kKnown[0];
const ListedToken* gListed = nullptr;
int gListedCount = 0;

bool knownTokenAt(size_t i, const char** mint, const char** symbol, uint8_t* decimals,
                  bool* listed) {
  if (i < kKnownCount) {
    *mint = kKnown[i].mint;
    *symbol = kKnown[i].symbol;
    *decimals = kKnown[i].decimals;
    if (listed) *listed = false;
    return true;
  }
  i -= kKnownCount;  // then the ones from Jupiter's list
  if (gListed == nullptr || i >= (size_t)gListedCount) return false;
  *mint = gListed[i].mint;
  *symbol = gListed[i].symbol;
  *decimals = gListed[i].decimals;
  if (listed) *listed = true;
  return true;
}

const char* knownTokenSymbol(const char* mint, bool* listed) {
  const char *m, *s;
  uint8_t d;
  bool fromList;
  for (size_t i = 0; knownTokenAt(i, &m, &s, &d, &fromList); i++) {
    if (strcmp(m, mint) == 0) {
      if (listed) *listed = fromList;
      return s;
    }
  }
  return nullptr;
}

void knownTokensSetListed(const ListedToken* list, int count) {
  gListed = list;
  gListedCount = list != nullptr && count > 0 ? (count > kMaxListed ? kMaxListed : count) : 0;
}

int listedTokenAdd(ListedToken* list, int count, int cap, const char* mint, const char* symbol,
                   int decimals) {
  if (count >= cap || mint == nullptr || symbol == nullptr) return count;
  size_t mlen = strlen(mint), slen = strlen(symbol);
  if (mlen < 32 || mlen > 44 || slen == 0 || slen > 10 || decimals < 0 || decimals > 18) return count;
  // Letters, digits and a few signs only: no look-alike letters from other alphabets, no
  // spaces that could hide something.
  for (size_t i = 0; i < slen; i++) {
    char c = symbol[i];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '-' || c == '_' || c == '$';
    if (!ok) return count;
  }
  for (const KnownToken& k : kKnown) {
    if (strcmp(k.mint, mint) == 0) return count;  // ours already
    // Another mint calling itself one of our names ("usdc", "SOL"): never.
    if (strcasecmp(k.symbol, symbol) == 0) return count;
  }
  if (strcasecmp(symbol, "SOL") == 0) return count;
  for (int i = 0; i < count; i++) {
    if (strcmp(list[i].mint, mint) == 0 || strcasecmp(list[i].symbol, symbol) == 0) return count;
  }
  ListedToken& t = list[count];
  memset(&t, 0, sizeof t);
  memcpy(t.mint, mint, mlen);
  memcpy(t.symbol, symbol, slen);
  t.decimals = (uint8_t)decimals;
  return count + 1;
}
