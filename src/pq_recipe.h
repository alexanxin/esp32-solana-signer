// The "Post-quantum key" setting: which recipe makes the ML-DSA-44 key (see mldsa_sign.h).
//
// Sigly (the default): its own path, m/44'/501'/0'/0'/759'. Exporting the main Solana
// account's private key never gives the post-quantum key away.
// Registry: the pq-key-registry recipe, from the main account's key. Other registry tools
// make the same key from the same words, but anyone with that exported key can too.
//
// One setting for the whole board, not one per wallet slot: a per-slot value in flash would
// show which slots are in use.
#pragma once

#include "mldsa_sign.h"

void pqRecipeBegin();                    // at boot: reads flash, hands it to mldsa_sign
MlDsaRecipe pqRecipe();                  // the current choice
void setPqRecipe(MlDsaRecipe recipe);    // saves to flash at once and takes effect at once
