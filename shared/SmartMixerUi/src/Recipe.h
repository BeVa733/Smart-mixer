#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace smart_mixer {
struct Ingredient {
  uint32_t id = 0;
  std::string name;
  uint32_t color = 0xF4C95D;
};
struct Recipe {
  uint32_t id = 0;
  std::string name;
  uint16_t ml1 = 0, ml2 = 0, ml3 = 0;
  // Ingredient slots are logical components, independent of physical pump assignment.
  uint32_t ingredientIds[3] = {};
  uint8_t firstPump = 1;
  bool reverseOrder = false; // Reverse the remaining two pumps after firstPump.
  // true: layers, the shaft follows the liquid level; false: mixed drink poured at the rim.
  bool layered = true;
};
inline bool validRecipe(const Recipe &r) {
  if(r.name.empty() || r.name.size() > 64 || r.ml1 > 1000 || r.ml2 > 1000 || r.ml3 > 1000 ||
     (r.ml1 == 0 && r.ml2 == 0 && r.ml3 == 0) || (r.firstPump < 1 || r.firstPump > 3) ||
     r.name.front() == ' ' || r.name.back() == ' ') return false;
  for(unsigned char c : r.name) if(c < 32 || c == 127) return false;
  return true;
}
// Check: before the confirmation the adapter may call MixerUi::rejectRecipe with a reason.
enum class IngredientAction { Save, Remove };
typedef void (*IngredientHandler)(void *,IngredientAction,const Ingredient &);
enum class RecipeAction { Save, Remove, Prepare, Check };
typedef void (*RecipeHandler)(void *, RecipeAction, const Recipe &);
}
