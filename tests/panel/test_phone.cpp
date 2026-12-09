#include <PhoneCatalog.h>
#include <PhoneHttp.h>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
using namespace smart_mixer;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
struct Files:CatalogFiles {
  std::map<std::string,std::string> files;
  bool fail=false;
  Read read(const char *path,std::string &out) override { if(!files.count(path)) return Missing;out=files[path];return Found; }
  bool write(const char *path,const std::string &bytes) override { if(fail)return false;files[path]=bytes;return true; }
};
PhoneRequest request(const std::string &path,const std::string &body="") { PhoneRequest r;r.method=body.empty() ? "GET" : "POST";r.path=path;r.body=body;return r; }
std::string form(uint32_t rev,const std::string &body) { return "revision="+std::to_string(rev)+"&"+body; }
int main(int argc,char **) {
  Files files;PanelCatalog catalog(files);std::string error;CHECK(catalog.load(error));
  // Line protocol used only by the browser test. The real C++ catalog remains
  // alive across requests, exercising its two-slot writes and validation.
  if(argc>1) {
    PhoneRequest r;
    while(std::getline(std::cin,r.method)&&std::getline(std::cin,r.path)&&std::getline(std::cin,r.body)) {
      const auto reply=phoneCatalog(catalog,r,true,"");
      std::cout<<reply.status<<'\n'<<reply.body<<std::endl;
    }
    return 0;
  }
  auto call=[&](const std::string &path,std::string body="",bool idle=true){
    if(path=="/api/ingredient/save"&&!body.empty()&&body.find("color=")==std::string::npos) body+="&color=%23F4C95D";
    return phoneCatalog(catalog,request(path,body),idle,idle ? "" : "Идёт налив");
  };
  CHECK(call("/api/catalog").body.find("\"editable\":true")!=std::string::npos);
  auto result=call("/api/ingredient/save",form(0,"id=0&name=%D0%A1%D0%BE%D0%BA"));CHECK(result.status==200&&result.changed);
  CHECK(catalog.data().ingredients[0].name=="Сок");CHECK(catalog.revision()==1);
  CHECK(catalog.data().ingredients[0].color==0xF4C95D);
  CHECK(call("/api/catalog").body.find("#f4c95d")!=std::string::npos);
  for(const char *bad:{"red","%2312345","%23gg0000","%2311223344"}) CHECK(call("/api/ingredient/save",form(1,std::string("id=0&name=BadColor&color=")+bad)).status==400);
  CHECK(call("/api/ingredient/save",form(0,"id=0&name=Water")).status==409);
  CHECK(call("/api/ingredient/save",form(1,"id=0&name=Water"),false).status==423);
  CHECK(catalog.revision()==1);
  CHECK(call("/api/ingredient/save",form(1,"id=0&name=Water")).status==200);
  CHECK(call("/api/ingredient/save",form(2,"id=0&name=Water")).status==422);
  for(const char *bad:{"id=0&id=1&name=X","id=-1&name=X","id=4294967296&name=X","id=0&name=%zz","id=0&name=%00","id=0&name=%0A","id=0&name=%C0%AF","id=0&name=+bad+","id=0&name="}) CHECK(call("/api/ingredient/save",form(2,bad)).status>=400);
  CHECK(call("/api/ingredient/save",std::string(2049,'a')).status==400);
  const std::string recipe="id=0&name=Drink&ml1=20&ml2=30&ml3=0&ingredient1=1&ingredient2=2&ingredient3=0&first=2&reverse=1&layered=1";
  CHECK(call("/api/recipe/save",form(2,recipe)).status==200);
  CHECK(catalog.data().recipes.size()==1&&catalog.data().recipes[0].firstPump==2&&catalog.data().recipes[0].reverseOrder);
  const auto json=call("/api/catalog").body;CHECK(json.find("\"ingredients\":[1,2,0]")!=std::string::npos);
  CHECK(call("/api/ingredient/delete",form(3,"id=1")).status==422);
  CHECK(call("/api/recipe/save",form(3,recipe+"&ml1=99999")).status==400);
  CHECK(call("/api/recipe/save",form(3,"id=0&name=X&ml1=65536&ml2=0&ml3=0&ingredient1=1&ingredient2=0&ingredient3=0&first=1&reverse=0&layered=1")).status==400);
  files.fail=true;CHECK(call("/api/recipe/delete",form(3,"id=1")).status==422);CHECK(catalog.data().recipes.size()==1&&catalog.revision()==3);
  files.fail=false;CHECK(call("/api/recipe/delete",form(3,"id=1")).status==200);
  CHECK(call("/api/ingredient/delete",form(4,"id=1")).status==200);
  CHECK(call("/api/ingredient/save",form(5,"id=0&name=%3Cscript%3E%22%5C")).status==200);
  CHECK(call("/api/catalog").body.find("<script>\\\"\\\\")!=std::string::npos);
  CHECK(call("/api/home","id=1").status==404);CHECK(call("/api/recipe/save").status==405);
  PanelCatalog reload(files);CHECK(reload.load(error));CHECK(reload.revision()==catalog.revision());CHECK(reload.data().ingredients.size()==2);
  const std::string head="POST /api/recipe/save HTTP/1.1\r\nHost: 192.168.4.1\r\nContent-Type: application/x-www-form-urlencoded;charset=UTF-8\r\nContent-Length: 3\r\nX-Mixer-Key: abc\r\nOrigin: http://192.168.4.1\r\n\r\n";
  PhoneHttp http;CHECK(http.parse(head)==200&&http.length==3&&http.key=="abc");
  auto parse=[](const std::string &h){PhoneHttp parser;return parser.parse(h);};
  CHECK(parse("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n")==200);
  CHECK(parse("GET / HTTP/1.1\r\nHost: attacker.test\r\n\r\n")==403);
  CHECK(parse("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\nContent-Length: 2\r\n\r\n")==400);
  CHECK(parse("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\nTransfer-Encoding: chunked\r\n\r\n")==400);
  CHECK(parse(std::string(2049,'x'))==431);
  std::string bad=head;bad.replace(bad.find("Length: 3"),9,"Length: 9999");CHECK(parse(bad)==413);
  bad=head;bad.replace(bad.find("Origin: http://192.168.4.1"),26,"Origin: http://attacker.test");CHECK(parse(bad)==403);
  bad=head;bad.insert(bad.size()-2,"Content-Length: 3\r\n");CHECK(parse(bad)==400);
  std::cout<<"Phone catalog, persistence and HTTP boundaries passed\n";
}
