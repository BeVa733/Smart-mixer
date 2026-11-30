#pragma once
#include <Recipe.h>
#include <string>
#include <vector>

namespace smart_mixer {
struct PanelData {
  std::vector<Recipe> recipes;
  std::string channels[2];
  uint32_t primeMs[2] = {};
};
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
  bool savePrime(unsigned pump,uint32_t ms,std::string &error);
  const PanelData &data() const { return data_; }
  bool writable() const { return writable_; }
private:
  CatalogFiles &files_;
  PanelData data_;
  uint32_t generation_=0;
  unsigned slot_=1;
  bool writable_=false;
  bool commit(const PanelData &next,std::string &error);
};
}
