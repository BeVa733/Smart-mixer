#include "PanelCatalog.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>

namespace smart_mixer { namespace {
const char *paths[]={"/catalog-a.txt","/catalog-b.txt"};
uint32_t crc(const std::string &bytes) {
  uint32_t value=UINT32_MAX;
  for(unsigned char byte:bytes) {
    value^=byte;
    for(unsigned i=0;i<8;++i) value=(value>>1)^((value&1) ? 0xEDB88320UL : 0);
  }
  return value^UINT32_MAX;
}
std::string number(uint32_t value) { char text[16]; snprintf(text,sizeof(text),"%lu",static_cast<unsigned long>(value)); return text; }
bool unsignedValue(const std::string &text,uint32_t &value) {
  if(text.empty() || text.size()>10) return false;
  value=0;
  for(char c:text) { if(c<'0'||c>'9'||value>(UINT32_MAX-static_cast<unsigned>(c-'0'))/10) return false; value=value*10+c-'0'; }
  return true;
}
bool validText(const std::string &name,size_t max,bool empty) {
  if(name.size()>max || (!empty&&name.empty())) return false;
  // Validate complete UTF-8 sequences, rejecting overlong/surrogate encodings.
  for(size_t i=0;i<name.size();) {
    const unsigned char c=name[i++];
    if(c<32||c==127) return false;
    if(c<128) continue;
    unsigned extra; uint32_t value,min;
    if(c>=0xC2&&c<=0xDF) { extra=1; value=c&31; min=0x80; }
    else if(c>=0xE0&&c<=0xEF) { extra=2; value=c&15; min=0x800; }
    else if(c>=0xF0&&c<=0xF4) { extra=3; value=c&7; min=0x10000; }
    else return false;
    if(i+extra>name.size()) return false;
    while(extra--) { const unsigned char next=name[i++]; if((next&0xC0)!=0x80) return false; value=(value<<6)|(next&63); }
    if(value<min||value>0x10FFFF||(value>=0xD800&&value<=0xDFFF)) return false;
  }
  return true;
}
bool line(const std::string &bytes,size_t &offset,std::string &out) {
  auto end=bytes.find('\n',offset); if(end==std::string::npos) return false;
  out=bytes.substr(offset,end-offset); offset=end+1; return out.size()<=160;
}
bool field(std::string &row,uint32_t &out) {
  auto end=row.find(' '); if(end==std::string::npos||!unsignedValue(row.substr(0,end),out)) return false;
  row.erase(0,end+1); return true;
}
const Ingredient *ingredient(const PanelData &data,uint32_t id) {
  for(const auto &item:data.ingredients) if(item.id==id) return &item;
  return nullptr;
}
void channelNames(PanelData &data) {
  for(unsigned p=0;p<3;++p) {
    const auto *item=ingredient(data,data.channelIngredient[p]);
    data.channels[p]=item ? item->name : "";
  }
}
bool references(const PanelData &data,const Recipe &r,bool requireComplete) {
  const uint16_t ml[]={r.ml1,r.ml2,r.ml3};
  for(unsigned i=0;i<3;++i) {
    if(r.ingredientIds[i] && !ingredient(data,r.ingredientIds[i])) return false;
    if(ml[i] && requireComplete && !r.ingredientIds[i]) return false;
    for(unsigned j=0;j<i;++j) if(ml[i] && ml[j] && r.ingredientIds[i] && r.ingredientIds[i]==r.ingredientIds[j]) return false;
  }
  return true;
}
std::string encode(const PanelData &data,uint32_t generation) {
  std::string body=number(generation)+"\nSMART_MIXER_INGREDIENTS 2\n";
  for(const auto &i:data.ingredients) body+=number(i.id)+" "+number(i.color)+" "+i.name+"\n";
  body+="SMART_MIXER_RECIPES 5\n";
  for(const auto &r:data.recipes) body+=number(r.id)+" "+number(r.ml1)+" "+number(r.ml2)+" "+number(r.ml3)+" "+number(r.firstPump)+" "+number(r.reverseOrder ? 1 : 0)+" "+number(r.layered ? 1 : 0)+" "+number(r.ingredientIds[0])+" "+number(r.ingredientIds[1])+" "+number(r.ingredientIds[2])+" "+r.name+"\n";
  body+="SMART_MIXER_CHANNELS 4\n";
  for(unsigned i=0;i<3;++i) {
    const uint32_t centiseconds=(data.primeMs[i]+5)/10;
    char time[24]; snprintf(time,sizeof(time),"%lu.%02lu",static_cast<unsigned long>(centiseconds/100),static_cast<unsigned long>(centiseconds%100));
    body+=number(i+1)+" "+time+" "+number(data.channelIngredient[i])+"\n";
  }
  char header[64]; snprintf(header,sizeof(header),"SMART_MIXER_PANEL 1 %08lX\n",static_cast<unsigned long>(crc(body)));
  return header+body;
}
bool decode(const std::string &bytes,PanelData &data,uint32_t &generation,bool &colored) {
  if(bytes.size()>16000) return false;
  size_t at=0; std::string row;
  if(!line(bytes,at,row)||row.size()!=28||row.compare(0,20,"SMART_MIXER_PANEL 1 ")) return false;
  uint32_t expected=0;
  for(size_t i=20;i<28;++i) {
    char c=row[i]; unsigned digit;
    if(c>='0'&&c<='9') digit=c-'0'; else if(c>='A'&&c<='F') digit=c-'A'+10; else return false;
    expected=(expected<<4)|digit;
  }
  if(crc(bytes.substr(at))!=expected || !line(bytes,at,row) || !unsignedValue(row,generation) || !generation) return false;
  if(!line(bytes,at,row)) return false;
  data=PanelData();
  colored=row=="SMART_MIXER_INGREDIENTS 2";
  const bool v5=colored||row=="SMART_MIXER_INGREDIENTS 1";
  if(v5) {
    while(line(bytes,at,row) && row!="SMART_MIXER_RECIPES 5") {
      uint32_t id,color=0xF4C95D;
      if(data.ingredients.size()>=64 || !field(row,id) || !id || id==UINT32_MAX ||
         (colored&&(!field(row,color)||color>0xFFFFFF)) ||
         !validText(row,48,false) || row.front()==' ' || row.back()==' ') return false;
      for(const auto &old:data.ingredients) if(old.id==id || old.name==row) return false;
      Ingredient item; item.id=id; item.name=row;item.color=color;data.ingredients.push_back(item);
    }
    if(row!="SMART_MIXER_RECIPES 5") return false;
  }
  const bool v4=v5 || row=="SMART_MIXER_RECIPES 4";
  if(!v4 && row!="SMART_MIXER_RECIPES 3") return false;
  const std::string channelHeader=v5 ? "SMART_MIXER_CHANNELS 4" : v4 ? "SMART_MIXER_CHANNELS 3" : "SMART_MIXER_CHANNELS 2";
  while(line(bytes,at,row)&&row!=channelHeader) {
    uint32_t id,a,b,c=0,first,reverse=0,layered,ids[3]={};
    if(data.recipes.size()>=32 || !field(row,id)||!field(row,a)||!field(row,b)||(v4&&!field(row,c))||!field(row,first)||(v4&&!field(row,reverse))||!field(row,layered)||(v5&&(!field(row,ids[0])||!field(row,ids[1])||!field(row,ids[2])))||
       !id||id==UINT32_MAX||a>1000||b>1000||c>1000||first<1||first>(v4 ? 3U : 2U)||reverse>1||layered>1||!validText(row,64,false)) return false;
    Recipe r; r.id=id; r.ml1=a; r.ml2=b; r.ml3=c; r.firstPump=first; r.reverseOrder=reverse!=0; r.layered=layered!=0; r.name=row;
    for(unsigned i=0;i<3;++i) r.ingredientIds[i]=ids[i];
    if(!references(data,r,false)) return false;
    if(!validRecipe(r)) return false;
    for(const auto &old:data.recipes) if(old.id==r.id||old.name==r.name) return false;
    data.recipes.push_back(r);
  }
  if(row!=channelHeader) return false;
  bool seen[3]={};
  const unsigned channels = v4 ? 3 : 2;
  for(unsigned i=0;i<channels;++i) {
    uint32_t pump;
    if(!line(bytes,at,row)||!field(row,pump)||pump<1||pump>channels||seen[pump-1]) return false;
    seen[pump-1]=true;
    auto end=row.find(' '); if(end==std::string::npos) return false;
    std::string time=row.substr(0,end); auto point=time.find('.'); uint32_t whole,fraction;
    if(point==std::string::npos||time.size()-point!=3||!unsignedValue(time.substr(0,point),whole)||
       !unsignedValue(time.substr(point+1),fraction)||whole>300||fraction>99||whole*100+fraction>30000) return false;
    data.primeMs[pump-1]=(whole*100+fraction)*10;
    std::string name=row.substr(end+1);
    if(v5) {
      if(!unsignedValue(name,data.channelIngredient[pump-1]) ||
         (data.channelIngredient[pump-1] && !ingredient(data,data.channelIngredient[pump-1]))) return false;
    } else {
      if(!validText(name,48,true)) return false;
      auto first=name.find_first_not_of(' '),last=name.find_last_not_of(' ');
      name=first==std::string::npos ? "" : name.substr(first,last-first+1);
      if(!name.empty()) {
        uint32_t id=0;
        for(const auto &old:data.ingredients) if(old.name==name) id=old.id;
        if(!id) { Ingredient item; item.id=data.ingredients.size()+1; item.name=name; id=item.id; data.ingredients.push_back(item); }
        data.channelIngredient[pump-1]=id;
      }
    }
  }
  channelNames(data);
  return at==bytes.size();
}
} // namespace
bool PanelCatalog::load(std::string &error) {
  writable_=false;ingredientResetPending_=false;bool found=false,damaged=false,selectedColored=false; uint32_t best=0; PanelData selected;
  for(unsigned i=0;i<2;++i) {
    std::string bytes; const auto result=files_.read(paths[i],bytes);
    if(result==CatalogFiles::Missing) continue;
    PanelData candidate;uint32_t generation;bool colored=false;
    if(result!=CatalogFiles::Found||!decode(bytes,candidate,generation,colored)) { damaged=true; continue; }
    if(!found||generation>best) { found=true; best=generation;selected=candidate;selectedColored=colored;slot_=i; }
  }
  if(!found&&damaged) { error="Хранилище повреждено. Автоматическая перезапись запрещена"; return false; }
  data_=found ? selected : PanelData(); generation_=best;writable_=true;ingredientResetPending_=found&&!selectedColored;
  if(ingredientResetPending_) {
    data_.ingredients.clear();
    for(auto &r:data_.recipes) for(auto &id:r.ingredientIds) id=0;
    for(unsigned p=0;p<3;++p) { data_.channelIngredient[p]=0;data_.channels[p].clear(); }
  }
  error.clear();return true;
}
bool PanelCatalog::resetLegacyIngredients(std::string &error) {
  if(!ingredientResetPending_) return true;
  ingredientResetPending_=false;
  if(commit(data_,error)) return true;
  ingredientResetPending_=true;return false;
}
bool PanelCatalog::commit(const PanelData &next,std::string &error) {
  if(!writable_||ingredientResetPending_||generation_==UINT32_MAX) { error="Хранилище недоступно для записи"; return false; }
  const auto bytes=encode(next,generation_+1); const unsigned slot=1-slot_;
  std::string check;
  if(!files_.write(paths[slot],bytes)||files_.read(paths[slot],check)!=CatalogFiles::Found||check!=bytes) {
    error="Не сохранено. Предыдущая версия оставлена"; return false;
  }
  data_=next; channelNames(data_); ++generation_; slot_=slot; error.clear(); return true;
}
bool PanelCatalog::saveRecipe(Recipe recipe,std::string &error) {
  if(!validRecipe(recipe)||!validText(recipe.name,64,false)) { error="Проверьте название и объёмы"; return false; }
  if(!references(data_,recipe,true)) { error="Выберите разные ингредиенты для ненулевых компонентов"; return false; }
  PanelData next=data_; bool updated=false;
  for(auto &old:next.recipes) {
    if(old.id!=recipe.id&&old.name==recipe.name) { error="Название уже существует"; return false; }
    if(recipe.id&&old.id==recipe.id) { old=recipe; updated=true; }
  }
  if(recipe.id&&!updated) { error="Рецепт не найден"; return false; }
  if(!recipe.id) {
    if(next.recipes.size()>=32) { error="Можно сохранить до 32 рецептов"; return false; }
    recipe.id=1;
    for(const auto &old:next.recipes) if(old.id>=recipe.id) recipe.id=old.id+1;
    if(recipe.id==UINT32_MAX) { error="Исчерпаны ID"; return false; }
    next.recipes.push_back(recipe);
  }
  return commit(next,error);
}
bool PanelCatalog::removeRecipe(uint32_t id,std::string &error) {
  PanelData next=data_;
  for(auto i=next.recipes.begin();i!=next.recipes.end();++i) if(i->id==id) { next.recipes.erase(i); return commit(next,error); }
  error="Рецепт не найден"; return false;
}
bool PanelCatalog::saveIngredient(Ingredient item,std::string &error) {
  if(item.color>0xFFFFFF) { error="Выберите цвет ингредиента";return false; }
  if(!validText(item.name,48,false) || item.name.front()==' ' || item.name.back()==' ') { error="Название ингредиента: до 24 букв"; return false; }
  PanelData next=data_; bool updated=false; uint32_t newId=1;
  for(auto &old:next.ingredients) {
    if(old.name==item.name && old.id!=item.id) { error="Такой ингредиент уже есть"; return false; }
    if(old.id>=newId) newId=old.id+1;
    if(item.id && old.id==item.id) { old=item; updated=true; }
  }
  if(item.id && !updated) { error="Ингредиент не найден"; return false; }
  if(!item.id) {
    if(next.ingredients.size()>=64 || newId==UINT32_MAX) { error="Можно сохранить до 64 ингредиентов"; return false; }
    item.id=newId; next.ingredients.push_back(item);
  }
  return commit(next,error);
}
bool PanelCatalog::removeIngredient(uint32_t id,std::string &error) {
  for(const auto &r:data_.recipes) for(auto used:r.ingredientIds) if(used==id && id) { error="Ингредиент используется в рецепте"; return false; }
  for(auto used:data_.channelIngredient) if(used==id && id) { error="Сначала освободите канал с этим ингредиентом"; return false; }
  PanelData next=data_;
  for(auto i=next.ingredients.begin();i!=next.ingredients.end();++i) if(i->id==id) { next.ingredients.erase(i); return commit(next,error); }
  error="Ингредиент не найден"; return false;
}
bool PanelCatalog::assignIngredient(unsigned pump,uint32_t id,std::string &error) {
  if(pump<1 || pump>3 || (id && !ingredient(data_,id))) { error="Выберите ингредиент из справочника"; return false; }
  for(unsigned p=0;p<3;++p) if(id && p!=pump-1 && data_.channelIngredient[p]==id) { error="Этот ингредиент уже назначен другому насосу"; return false; }
  PanelData next=data_; next.channelIngredient[pump-1]=id; return commit(next,error);
}
// Compatibility helper for old adapters: one atomic snapshot, including a new ingredient.
bool PanelCatalog::saveChannel(unsigned pump,const std::string &name,std::string &error) {
  if(pump<1||pump>3||!validText(name,48,true)) { error="Проверьте имя канала"; return false; }
  std::string clean=name;auto first=clean.find_first_not_of(' '),last=clean.find_last_not_of(' ');
  clean=first==std::string::npos ? "" : clean.substr(first,last-first+1);
  PanelData next=data_; uint32_t id=0,nextId=1;
  for(const auto &old:next.ingredients) { if(old.name==clean) id=old.id; if(old.id>=nextId) nextId=old.id+1; }
  if(!clean.empty() && !id) {
    if(next.ingredients.size()>=64 || nextId==UINT32_MAX) { error="Справочник заполнен"; return false; }
    Ingredient item; item.id=nextId; item.name=clean; id=item.id; next.ingredients.push_back(item);
  }
  next.channelIngredient[pump-1]=id; return commit(next,error);
}
bool PanelCatalog::savePrime(unsigned pump,uint32_t ms,std::string &error) {
  if(pump<1||pump>3||ms<500||ms>300000) { error="Время трассы: 0.5–300 с"; return false; }
  PanelData next=data_; next.primeMs[pump-1]=((ms+5)/10)*10; return commit(next,error);
}
bool resolveRecipe(const PanelData &data,const Recipe &r,Recipe &physical,std::string &error) {
  if(!validRecipe(r) || !references(data,r,true)) { error="Откройте рецепт и выберите ингредиенты для каждого компонента"; return false; }
  const uint16_t ml[]={r.ml1,r.ml2,r.ml3};
  unsigned pumps[3]={}; uint16_t volumes[3]={};
  for(unsigned i=0;i<3;++i) if(ml[i]) {
    const auto *item=ingredient(data,r.ingredientIds[i]);
    for(unsigned p=0;p<3;++p) if(data.channelIngredient[p]==item->id) {
      if(pumps[i]) { error="Ингредиент назначен нескольким насосам: "+item->name; return false; }
      pumps[i]=p+1;
    }
    if(!pumps[i]) { error="Не загружен ингредиент: "+item->name+". Назначьте его в разделе каналов"; return false; }
    volumes[pumps[i]-1]=ml[i];
  }
  unsigned logical[3]={r.firstPump,0,0},at=1;
  for(unsigned p=1;p<=3;++p) if(p!=r.firstPump) logical[at++]=p;
  if(r.reverseOrder) { unsigned p=logical[1];logical[1]=logical[2];logical[2]=p; }
  unsigned order[3]={},n=0;
  for(unsigned slot:logical) if(ml[slot-1]) order[n++]=pumps[slot-1];
  for(unsigned p=1;p<=3;++p) { bool used=false;for(unsigned i=0;i<n;++i) if(order[i]==p) used=true;if(!used) order[n++]=p; }
  physical=r; physical.ml1=volumes[0];physical.ml2=volumes[1];physical.ml3=volumes[2];
  physical.firstPump=order[0];physical.reverseOrder=order[1]>order[2]; error.clear(); return true;
}
} // namespace smart_mixer
