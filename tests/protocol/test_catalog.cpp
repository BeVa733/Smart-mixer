#include <PanelCatalog.h>
#include <map>
#include <iostream>
#include <cstdlib>
using namespace smart_mixer;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
struct Files:CatalogFiles {
  std::map<std::string,std::string> files;
  bool torn=false,fail=false;
  Read read(const char *name,std::string &bytes) override {
    auto i=files.find(name); if(i==files.end()) return Missing; bytes=i->second; return Found;
  }
  bool write(const char *name,const std::string &bytes) override {
    if(fail) return false;
    files[name]=torn ? bytes.substr(0,bytes.size()/2) : bytes; return !torn;
  }
};
int main() {
  Files files; PanelCatalog catalog(files); std::string error;
  CHECK(catalog.load(error)); CHECK(catalog.writable());
  Recipe r; r.name="Тестовый напиток"; r.ml1=20; r.ml2=30; r.firstPump=2; r.layered=false;
  CHECK(catalog.saveRecipe(r,error)); CHECK(catalog.data().recipes.size()==1);
  CHECK(catalog.saveChannel(1,"Яблочный сок",error)); CHECK(catalog.savePrime(1,12345,error));
  PanelCatalog reboot(files); CHECK(reboot.load(error)); CHECK(reboot.data().recipes[0].firstPump==2);
  CHECK(!reboot.data().recipes[0].layered); CHECK(reboot.data().channels[0]=="Яблочный сок"); CHECK(reboot.data().primeMs[0]==12350);
  files.torn=true; CHECK(!reboot.saveChannel(1,"Не сохранено",error)); CHECK(reboot.data().channels[0]=="Яблочный сок");
  PanelCatalog afterTorn(files); CHECK(afterTorn.load(error)); CHECK(afterTorn.data().channels[0]=="Яблочный сок");
  files.torn=false; CHECK(afterTorn.saveChannel(2,"Вода",error));
  CHECK(!afterTorn.saveRecipe(r,error)); // duplicate name
  r.id=afterTorn.data().recipes[0].id; r.ml1=40; CHECK(afterTorn.saveRecipe(r,error));
  r.id=0; r.name="\xC0\xAF"; CHECK(!afterTorn.saveRecipe(r,error)); // invalid UTF-8
  CHECK(!afterTorn.savePrime(1,499,error)); CHECK(!afterTorn.savePrime(2,300001,error));
  for(unsigned i=1;i<32;++i) { r.name="Рецепт "+std::to_string(i); CHECK(afterTorn.saveRecipe(r,error)); }
  r.name="Лишний"; CHECK(!afterTorn.saveRecipe(r,error));
  CHECK(afterTorn.removeRecipe(1,error)); PanelCatalog removed(files); CHECK(removed.load(error)); CHECK(removed.data().recipes.size()==31);
  Files damaged; damaged.files["/catalog-a.txt"]="broken"; PanelCatalog bad(damaged); CHECK(!bad.load(error));
  CHECK(!bad.saveChannel(1,"Не затирать",error)); CHECK(damaged.files["/catalog-a.txt"]=="broken");
  // CRC must detect an intact-length change, falling back to the other slot.
  Files checksum=files;
  checksum.files["/catalog-a.txt"][checksum.files["/catalog-a.txt"].size()-3]^=1;
  PanelCatalog fallback(checksum); CHECK(fallback.load(error));
  files.fail=true; CHECK(!removed.removeRecipe(2,error)); CHECK(removed.data().recipes.size()==31);
  std::cout<<"Catalog recovery scenarios passed\n";
}
