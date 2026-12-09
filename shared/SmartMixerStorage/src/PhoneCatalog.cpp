#include "PhoneCatalog.h"
#include <RecipeGlass.h>
#include <limits.h>
#include <stdio.h>
#include <map>

namespace smart_mixer {
namespace {
std::string number(uint32_t n) { char out[16];snprintf(out,sizeof(out),"%lu",static_cast<unsigned long>(n));return out; }
bool integer(const std::string &s,uint32_t &n) {
  if(s.empty()||s.size()>10) return false;
  n=0;
  for(char c:s) { if(c<'0'||c>'9'||n>(UINT32_MAX-static_cast<unsigned>(c-'0'))/10) return false;n=n*10+c-'0'; }
  return true;
}
int hex(char c) { return c>='0'&&c<='9' ? c-'0' : c>='a'&&c<='f' ? c-'a'+10 : c>='A'&&c<='F' ? c-'A'+10 : -1; }
bool unquote(const std::string &in,std::string &out) {
  out.clear();
  for(size_t i=0;i<in.size();++i) {
    char c=in[i];
    if(c=='%') {
      if(i+2>=in.size()||hex(in[i+1])<0||hex(in[i+2])<0) return false;
      c=static_cast<char>(hex(in[i+1])*16+hex(in[i+2]));i+=2;
    } else if(c=='+') c=' ';
    if(static_cast<unsigned char>(c)<32||c==127) return false;
    out+=c;
  }
  return true;
}
bool form(const std::string &body,std::map<std::string,std::string> &fields) {
  if(body.empty()||body.size()>2048) return false;
  size_t at=0;
  while(at<body.size()) {
    const size_t end=body.find('&',at),stop=end==std::string::npos ? body.size() : end;
    const size_t eq=body.find('=',at);std::string key,value;
    if(eq==std::string::npos||eq>=stop||!unquote(body.substr(at,eq-at),key)||!unquote(body.substr(eq+1,stop-eq-1),value)||key.empty()||key.size()>24||value.size()>192||fields.size()>=16||!fields.emplace(key,value).second) return false;
    if(end!=std::string::npos&&end+1==body.size()) return false;
    at=stop+1;
  }
  return true;
}
PhoneReply failure(unsigned code,const std::string &message) { return PhoneReply(code,"{\"error\":"+phoneJsonString(message)+"}"); }
std::string colorText(uint32_t color) { char out[8];snprintf(out,sizeof(out),"#%06lx",static_cast<unsigned long>(color&0xFFFFFF));return out; }
bool colorValue(const std::string &text,uint32_t &color) {
  if(text.size()!=7||text[0]!='#') return false;
  color=0;for(unsigned i=1;i<7;++i) { const int digit=hex(text[i]);if(digit<0) return false;color=(color<<4)|digit; }return true;
}
std::string snapshot(const PanelCatalog &catalog,bool editable,const std::string &reason) {
  const auto &data=catalog.data();
  std::string out="{\"revision\":"+number(catalog.revision())+",\"editable\":"+(editable&&catalog.writable() ? "true" : "false")+",\"reason\":"+phoneJsonString(reason)+",\"ingredients\":[";
  bool comma=false;
  for(const auto &i:data.ingredients) { if(comma) out+=',';comma=true;out+="{\"id\":"+number(i.id)+",\"name\":"+phoneJsonString(i.name)+",\"color\":"+phoneJsonString(colorText(i.color))+"}"; }
  out+="],\"recipes\":[";comma=false;
  for(const auto &r:data.recipes) {
    if(comma) out+=',';
    comma=true;
    out+="{\"id\":"+number(r.id)+",\"name\":"+phoneJsonString(r.name)+",\"ml\":["+number(r.ml1)+","+number(r.ml2)+","+number(r.ml3)+"],\"ingredients\":["+number(r.ingredientIds[0])+","+number(r.ingredientIds[1])+","+number(r.ingredientIds[2])+"],\"first\":"+number(r.firstPump)+",\"reverse\":"+(r.reverseOrder ? "true" : "false")+",\"layered\":"+(r.layered ? "true" : "false")+",\"glass\":[";
    const auto glass=recipeGlass(r,data.ingredients);
    for(unsigned i=0;i<glass.count;++i) { if(i) out+=',';out+="{\"color\":"+phoneJsonString(colorText(glass.layers[i].color))+",\"ml\":"+number(glass.layers[i].ml)+"}"; }
    out+="]}";
  }
  return out+"]}";
}
}
std::string phoneJsonString(const std::string &s) {
  std::string out="\"";
  for(unsigned char c:s) {
    if(c=='"'||c=='\\') { out+='\\';out+=static_cast<char>(c); }
    else if(c<32) { char escape[7];snprintf(escape,sizeof(escape),"\\u%04x",c);out+=escape; }
    else out+=static_cast<char>(c);
  }
  return out+'"';
}
PhoneReply phoneCatalog(PanelCatalog &catalog,const PhoneRequest &request,bool editable,const std::string &reason) {
  if(request.method=="GET"&&request.path=="/api/catalog") return PhoneReply(200,snapshot(catalog,editable,reason));
  const bool saveRecipe=request.path=="/api/recipe/save",removeRecipe=request.path=="/api/recipe/delete";
  const bool saveIngredient=request.path=="/api/ingredient/save",removeIngredient=request.path=="/api/ingredient/delete";
  if(!saveRecipe&&!removeRecipe&&!saveIngredient&&!removeIngredient) return failure(404,"Страница не найдена");
  if(request.method!="POST") return failure(405,"Нужен запрос POST");
  std::map<std::string,std::string> fields;
  if(!form(request.body,fields)) return failure(400,"Некорректные данные формы");
  uint32_t revision,id;
  if(!integer(fields["revision"],revision)||!integer(fields["id"],id)) return failure(400,"Некорректный ID или версия каталога");
  if(!editable||!catalog.writable()) return failure(423,reason.empty() ? "Панель сейчас недоступна для записи" : reason);
  if(revision!=catalog.revision()) return failure(409,"Каталог изменился. Обновите список перед сохранением");
  std::string error;bool saved=false;
  if(saveRecipe) {
    uint32_t ml[3],ids[3],first,reverse,layered;
    for(unsigned i=0;i<3;++i) {
      const auto suffix=number(i+1);
      if(!integer(fields["ml"+suffix],ml[i])||ml[i]>1000||!integer(fields["ingredient"+suffix],ids[i])) return failure(400,"Проверьте ингредиенты и объёмы: 0–1000 мл");
    }
    if(!integer(fields["first"],first)||first<1||first>3||!integer(fields["reverse"],reverse)||reverse>1||!integer(fields["layered"],layered)||layered>1) return failure(400,"Проверьте режим и порядок налива");
    Recipe r;r.id=id;r.name=fields["name"];r.ml1=ml[0];r.ml2=ml[1];r.ml3=ml[2];r.firstPump=first;r.reverseOrder=reverse;r.layered=layered;
    for(unsigned i=0;i<3;++i) r.ingredientIds[i]=ids[i];
    saved=catalog.saveRecipe(r,error);
  } else if(removeRecipe) saved=catalog.removeRecipe(id,error);
  else if(saveIngredient) {
    Ingredient item;item.id=id;item.name=fields["name"];
    if(!colorValue(fields["color"],item.color)) return failure(400,"Выберите цвет ингредиента");
    saved=catalog.saveIngredient(item,error);
  }
  else saved=catalog.removeIngredient(id,error);
  return saved ? PhoneReply(200,snapshot(catalog,editable,reason),true) : failure(422,error);
}
}
