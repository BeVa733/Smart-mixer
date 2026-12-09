#pragma once
#include <Recipe.h>
#include <string>
#include <vector>

namespace smart_mixer {
struct PanelData {
  std::vector<Recipe> recipes;
  std::vector<Ingredient> ingredients;
  uint32_t channelIngredient[3] = {};
  std::string channels[3];
  uint32_t primeMs[3] = {};
};
// Resolve logical recipe components to physical pumps, preserving component order.
bool resolveRecipe(const PanelData &,const Recipe &,Recipe &physical,std::string &error);
class CatalogFiles {
public:
  enum Read { Missing, Found, Failed };
  virtual ~CatalogFiles() {}
  virtual Read read(const char *path,std::string &bytes)=0;
  virtual bool write(const char *path,const std::string &bytes)=0;
};
// A complete catalog in two independent slots. CRC covers generation + data.
// A torn new slot cannot replace the previous verified snapshot in memory.
class PanelCatalog {
public:
  explicit PanelCatalog(CatalogFiles &files):files_(files) {}
  bool load(std::string &error);
  bool saveRecipe(Recipe recipe,std::string &error);
  bool removeRecipe(uint32_t id,std::string &error);
  bool saveChannel(unsigned pump,const std::string &name,std::string &error);
  bool saveIngredient(Ingredient ingredient,std::string &error);
  bool removeIngredient(uint32_t id,std::string &error);
  bool assignIngredient(unsigned pump,uint32_t ingredientId,std::string &error);
  bool savePrime(unsigned pump,uint32_t ms,std::string &error);
  const PanelData &data() const { return data_; }
  bool writable() const { return writable_&&!ingredientResetPending_; }
  bool ingredientResetPending() const { return ingredientResetPending_; }
  // Explicitly authorised one-time clearing of the pre-colour ingredient schema.
  // The adapter must call this only when storage writes are safe.
  bool resetLegacyIngredients(std::string &error);
  uint32_t revision() const { return generation_; }
private:
  CatalogFiles &files_;
  PanelData data_;
  uint32_t generation_=0;
  unsigned slot_=1;
  bool writable_=false;
  bool ingredientResetPending_=false;
  bool commit(const PanelData &next,std::string &error);
};
}
