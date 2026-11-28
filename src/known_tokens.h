#pragma once
#include <stddef.h>
#include <stdint.h>

// Symbol for a well-known mainnet mint ("USDC"), or nullptr. Used by the Dashboard and by
// the Signer's sign screen, so it lives on its own (the C3 build has no Dashboard).
const char* knownTokenSymbol(const char* mint);

// The i-th well-known token (0, 1, 2, ...), false past the end. The swap screen walks this
// list to recognise which token a swap uses (see tx_decode.cpp).
bool knownTokenAt(size_t i, const char** mint, const char** symbol, uint8_t* decimals);
