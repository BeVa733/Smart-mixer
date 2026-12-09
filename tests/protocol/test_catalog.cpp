#include <PanelCatalog.h>
#include <map>
#include <iostream>
#include <cstdlib>
#include <cstdio>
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
std::string snapshot(const std::string &body) {
  uint32_t crc=UINT32_MAX;
  for(unsigned char c:body) { crc^=c; for(unsigned i=0;i<8;++i) crc=(crc>>1)^((crc&1)?0xEDB88320UL:0); }
  char header[64]; snprintf(header,sizeof(header),"SMART_MIXER_PANEL 1 %08lX\n",static_cast<unsigned long>(crc^UINT32_MAX));
  return header+body;
}
void migrationTests() {
  Files files;
  files.files["/catalog-a.txt"]=snapshot("7\nSMART_MIXER_RECIPES 3\n1 10 20 2 1 Old layers\n2 0 30 1 0 Old mixed\nSMART_MIXER_CHANNELS 2\n1 1.25 Juice\n2 2.50 Water\n");
  const auto original=files.files;
  PanelCatalog old(files); std::string error; CHECK(old.load(error)); CHECK(files.files==original);
  CHECK(old.data().recipes.size()==2 && old.data().recipes[0].firstPump==2);
  CHECK(old.data().recipes[0].ml3==0 && !old.data().recipes[0].reverseOrder);
  CHECK(old.data().channels[2].empty() && old.data().primeMs[2]==0);
  CHECK(old.ingredientResetPending()&&!old.writable()&&old.data().ingredients.empty());
  CHECK(old.data().primeMs[0]==1250&&old.data().primeMs[1]==2500);
  CHECK(old.resetLegacyIngredients(error));
  CHECK(old.saveChannel(1,"Juice",error));CHECK(old.saveChannel(2,"Water",error));
  CHECK(old.saveChannel(3,"Third",error)); CHECK(old.savePrime(3,2345,error));
  Recipe r=old.data().recipes[0]; r.ml3=15; r.firstPump=3; r.reverseOrder=true;
  for(unsigned i=0;i<3;++i) r.ingredientIds[i]=i+1;
  CHECK(old.saveRecipe(r,error)); PanelCatalog reboot(files); CHECK(reboot.load(error));
  CHECK(reboot.data().recipes[0].ml3==15 && reboot.data().recipes[0].firstPump==3 && reboot.data().recipes[0].reverseOrder);
  CHECK(reboot.data().recipes[1].ml2==30 && !reboot.data().recipes[1].layered);
  CHECK(reboot.data().channels[0]=="Juice" && reboot.data().channels[2]=="Third" && reboot.data().primeMs[2]==2350);
  CHECK(!reboot.saveChannel(4,"Bad",error) && !reboot.savePrime(4,1000,error));
  r.ml1=r.ml2=0; CHECK(reboot.saveRecipe(r,error)); // P3-only recipe
  r.ml3=1001; CHECK(!reboot.saveRecipe(r,error));
  r.ml3=10; r.firstPump=4; CHECK(!reboot.saveRecipe(r,error));
  Files malformed;
  malformed.files["/catalog-a.txt"]=snapshot("1\nSMART_MIXER_RECIPES 4\n1 10 20 30 3 2 1 Bad order\nSMART_MIXER_CHANNELS 3\n1 0.00 \n2 0.00 \n3 0.00 \n");
  PanelCatalog bad(malformed); CHECK(!bad.load(error) && !bad.writable());
}
void ingredientTests() {
  Files files;PanelCatalog catalog(files);std::string error;CHECK(catalog.load(error));
  for(const char *name:{"Сок","Вода","Сироп"}) { Ingredient item;item.name=name;CHECK(catalog.saveIngredient(item,error)); }
  Recipe r;r.name="Напиток";r.ml1=10;r.ml2=20;r.ml3=30;
  for(unsigned i=0;i<3;++i) r.ingredientIds[i]=i+1;
  CHECK(catalog.saveRecipe(r,error));r=catalog.data().recipes.front();
  Recipe physical;CHECK(!resolveRecipe(catalog.data(),r,physical,error));
  CHECK(catalog.assignIngredient(1,3,error));CHECK(catalog.assignIngredient(2,1,error));CHECK(catalog.assignIngredient(3,2,error));
  CHECK(resolveRecipe(catalog.data(),r,physical,error));CHECK(physical.ml1==30 && physical.ml2==10 && physical.ml3==20);
  const unsigned orders[6][3]={{1,2,3},{1,3,2},{2,1,3},{2,3,1},{3,1,2},{3,2,1}};
  const unsigned map[]={2,3,1};
  for(unsigned order=0;order<6;++order) for(unsigned mask=1;mask<8;++mask) {
    Recipe input=r;input.firstPump=order/2+1;input.reverseOrder=order%2;
    if(!(mask&1)) input.ml1=0;
    if(!(mask&2)) input.ml2=0;
    if(!(mask&4)) input.ml3=0;
    CHECK(resolveRecipe(catalog.data(),input,physical,error));
    const uint16_t logicalMl[]={input.ml1,input.ml2,input.ml3},physicalMl[]={physical.ml1,physical.ml2,physical.ml3};
    unsigned resolvedOrder=(physical.firstPump-1)*2+(physical.reverseOrder?1:0);
    std::vector<unsigned> expected,actual;
    for(unsigned slot:orders[order]) if(logicalMl[slot-1]) expected.push_back(map[slot-1]);
    for(unsigned pump:orders[resolvedOrder]) if(physicalMl[pump-1]) actual.push_back(pump);
    CHECK(actual==expected);
  }
  CHECK(!catalog.assignIngredient(1,1,error)); // another pump already holds this ingredient
  CHECK(!catalog.removeIngredient(1,error));CHECK(!catalog.removeIngredient(3,error));
  Ingredient rename=catalog.data().ingredients[0];rename.name="Апельсиновый сок";CHECK(catalog.saveIngredient(rename,error));
  CHECK(catalog.data().channels[1]==rename.name && catalog.data().recipes[0].ingredientIds[0]==rename.id);
  CHECK(resolveRecipe(catalog.data(),r,physical,error));
  rename.name="Вода";CHECK(!catalog.saveIngredient(rename,error));
  CHECK(catalog.assignIngredient(2,0,error));CHECK(!resolveRecipe(catalog.data(),r,physical,error));
  PanelData ambiguous=catalog.data();ambiguous.channelIngredient[0]=ambiguous.channelIngredient[1]=1;
  CHECK(!resolveRecipe(ambiguous,r,physical,error));
  Recipe invalid=r;invalid.ingredientIds[0]=999;CHECK(!catalog.saveRecipe(invalid,error));
  invalid=r;invalid.ingredientIds[1]=1;CHECK(!catalog.saveRecipe(invalid,error));
  invalid=r;invalid.ingredientIds[0]=0;CHECK(!resolveRecipe(catalog.data(),invalid,physical,error));CHECK(!catalog.saveRecipe(invalid,error));
  PanelCatalog reload(files);CHECK(reload.load(error));CHECK(reload.data().ingredients[0].id==1 && reload.data().recipes[0].ingredientIds[2]==3);
  files.torn=true;rename=catalog.data().ingredients[0];rename.name="Не записано";CHECK(!catalog.saveIngredient(rename,error));
  PanelCatalog recovered(files);CHECK(recovered.load(error));CHECK(recovered.data().ingredients[0].name=="Апельсиновый сок");
  files.torn=false;
  for(unsigned i=3;i<64;++i) { Ingredient item;item.name="Компонент "+std::to_string(i);CHECK(recovered.saveIngredient(item,error)); }
  Ingredient extra;extra.name="Лишний";CHECK(!recovered.saveIngredient(extra,error));
  CHECK(recovered.removeIngredient(recovered.data().ingredients.back().id,error));
  Files old;old.files["/catalog-a.txt"]=snapshot("1\nSMART_MIXER_RECIPES 4\n1 10 20 0 1 0 1 Legacy\nSMART_MIXER_CHANNELS 3\n1 1.00  Juice \n2 1.00 Water\n3 0.00 \n");
  auto original=old.files;PanelCatalog legacy(old);CHECK(legacy.load(error));CHECK(old.files==original);
  CHECK(legacy.data().ingredients.empty()&&legacy.ingredientResetPending());CHECK(!resolveRecipe(legacy.data(),legacy.data().recipes[0],physical,error));
  CHECK(legacy.resetLegacyIngredients(error));
  CHECK(legacy.savePrime(1,1000,error));PanelCatalog legacyReload(old);CHECK(legacyReload.load(error));
  CHECK(legacyReload.data().recipes[0].ingredientIds[0]==0); // never infer historical recipe composition
}
void colorResetTests() {
  Files files;
  files.files["/catalog-a.txt"]=snapshot("7\nSMART_MIXER_INGREDIENTS 1\n1 Juice\n2 Water\nSMART_MIXER_RECIPES 5\n1 10 20 0 2 1 1 1 2 0 Keep recipe\nSMART_MIXER_CHANNELS 4\n1 1.25 1\n2 2.50 2\n3 0.00 0\n");
  const auto original=files.files;PanelCatalog old(files);std::string error;CHECK(old.load(error));
  CHECK(files.files==original&&old.ingredientResetPending()&&!old.writable());
  CHECK(old.data().ingredients.empty()&&old.data().recipes.size()==1);
  const auto recipe=old.data().recipes[0];CHECK(recipe.name=="Keep recipe"&&recipe.ml1==10&&recipe.ml2==20&&recipe.firstPump==2&&recipe.reverseOrder);
  for(auto id:recipe.ingredientIds) CHECK(!id);
  for(auto id:old.data().channelIngredient) CHECK(!id);
  CHECK(old.data().primeMs[0]==1250&&old.data().primeMs[1]==2500);
  files.torn=true;CHECK(!old.resetLegacyIngredients(error));CHECK(old.ingredientResetPending()&&!old.writable());
  CHECK(files.files["/catalog-a.txt"]==original.at("/catalog-a.txt"));
  files.torn=false;PanelCatalog retry(files);CHECK(retry.load(error)&&retry.ingredientResetPending());CHECK(retry.resetLegacyIngredients(error));
  CHECK(retry.writable()&&!retry.ingredientResetPending()&&retry.revision()==8);
  Ingredient item;item.name="Красный";item.color=0x9A0F10;CHECK(retry.saveIngredient(item,error));
  item.name="Bad";item.color=0x1000000;CHECK(!retry.saveIngredient(item,error));
  PanelCatalog reboot(files);CHECK(reboot.load(error));CHECK(!reboot.ingredientResetPending());
  CHECK(reboot.data().ingredients.size()==1&&reboot.data().ingredients[0].color==0x9A0F10);
  CHECK(reboot.data().recipes[0].ingredientIds[0]==0); // reused ID 1 cannot relink a recipe
  auto saved=files.files;CHECK(reboot.resetLegacyIngredients(error));CHECK(saved==files.files);
}
int main() {
  migrationTests();ingredientTests();colorResetTests();
  Files files; PanelCatalog catalog(files); std::string error;
  CHECK(catalog.load(error)); CHECK(catalog.writable());
  for(unsigned i=1;i<=3;++i) { Ingredient item;item.name="Ингредиент "+std::to_string(i);CHECK(catalog.saveIngredient(item,error)); }
  Recipe r;r.ingredientIds[0]=1;r.ingredientIds[1]=2; r.name="Тестовый напиток"; r.ml1=20; r.ml2=30; r.firstPump=2; r.layered=false;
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
