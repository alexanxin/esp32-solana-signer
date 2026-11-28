#pragma once

// Symbol for a well-known mainnet mint ("USDC"), or nullptr. Used by the Dashboard and by
// the Signer's sign screen, so it lives on its own (the C3 build has no Dashboard).
const char* knownTokenSymbol(const char* mint);
