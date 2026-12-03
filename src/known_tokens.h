#pragma once
#include <stddef.h>
#include <stdint.h>

// Symbol for a well-known mainnet mint ("USDC"), or nullptr. Used by the Dashboard and by
// the Signer's sign screen, so it lives on its own (the C3 build has no Dashboard).
// `listed` (optional) says where the name came from: false = Sigly's own list below,
// true = Jupiter's verified list that the Dashboard saved (see ListedToken).
const char* knownTokenSymbol(const char* mint, bool* listed = nullptr);

// The i-th well-known token (0, 1, 2, ...), false past the end. The swap screen walks this
// list to recognise which token a swap uses (see tx_decode.cpp).
bool knownTokenAt(size_t i, const char** mint, const char** symbol, uint8_t* decimals,
                  bool* listed = nullptr);

// ---- More names, from Jupiter's verified token list ----------------------------------------
// The Dashboard (online) asks Jupiter for the names of the tokens you hold and of the most
// traded ones, keeps only those Jupiter marks verified, and saves them. The Signer (offline)
// loads them, so a swap or send of those tokens shows a name instead of "can't read". The
// screen says when a name comes from this list: it is Jupiter's word, not Sigly's own.
struct ListedToken {
  char mint[45];
  char symbol[12];
  uint8_t decimals;
};
constexpr int kMaxListed = 48;

// Uses `list` (count entries) as the extra names from now on. The pointer is kept.
void knownTokensSetListed(const ListedToken* list, int count);

// Adds one token to `list` if it is safe to show: a plain short ASCII symbol, a sensible
// decimals value, not one of Sigly's own tokens, not already there, and not pretending to
// be one of Sigly's own names ("USDC" with another mint). Returns the new count.
int listedTokenAdd(ListedToken* list, int count, int cap, const char* mint, const char* symbol,
                   int decimals);
