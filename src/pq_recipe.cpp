#include "pq_recipe.h"

#include <Preferences.h>  // key-value storage in flash ("NVS")

void pqRecipeBegin() {
  Preferences prefs;
  prefs.begin("ui", true);  // the same folder as "Unknown transactions"; true = read only
  // Anything but 1 (nothing saved, or an unknown value) means the default recipe.
  uint8_t v = prefs.getUChar("pqrecipe", 0);
  prefs.end();
  setMlDsaRecipe(v == 1 ? MlDsaRecipe::kRegistry : MlDsaRecipe::kSigly);
}

MlDsaRecipe pqRecipe() { return mldsaRecipe(); }

void setPqRecipe(MlDsaRecipe recipe) {
  setMlDsaRecipe(recipe);
  Preferences prefs;
  prefs.begin("ui", false);
  prefs.putUChar("pqrecipe", (uint8_t)mldsaRecipe());
  prefs.end();
}
