#include "known_tokens.h"

#include <string.h>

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

bool knownTokenAt(size_t i, const char** mint, const char** symbol, uint8_t* decimals) {
  if (i >= sizeof kKnown / sizeof kKnown[0]) return false;
  *mint = kKnown[i].mint;
  *symbol = kKnown[i].symbol;
  *decimals = kKnown[i].decimals;
  return true;
}

const char* knownTokenSymbol(const char* mint) {
  for (const KnownToken& k : kKnown) {
    if (strcmp(k.mint, mint) == 0) return k.symbol;
  }
  return nullptr;
}
