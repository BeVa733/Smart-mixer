#include <PanelApp.h>
#include <SDL2/SDL.h>
#include <deque>
#include <vector>
#include <iostream>
#include <cstdlib>
#include <cstring>
using namespace smart_mixer;
using namespace smart_mixer::protocol;
uint32_t panelTestNow=0;
TestLittleFS LittleFS;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n';std::exit(1); } } while(false)
struct Wire {
  std::deque<char> bytes;
  int available() { return static_cast<int>(bytes.size()); }
  int read() { unsigned char c=bytes.front();bytes.pop_front();return c; }
  size_t tryWrite(const char *data,size_t length) { const size_t n=length<7 ? length : 7; for(size_t i=0;i<n;++i) bytes.push_back(data[i]);return n; }
};
lv_obj_t *findButton(lv_obj_t *root,const char *name) {
  if(lv_obj_has_flag(root,LV_OBJ_FLAG_CLICKABLE)) {
    auto *label=lv_obj_get_child(root,0);
    if(label&&lv_obj_check_type(label,&lv_label_class)&&!strcmp(lv_label_get_text(label),name)) return root;
  }
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) if(auto *found=findButton(lv_obj_get_child(root,i),name)) return found;
  return nullptr;
}
lv_obj_t *findClass(lv_obj_t *root,const lv_obj_class_t *type) {
  if(lv_obj_check_type(root,type)) return root;
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) if(auto *found=findClass(lv_obj_get_child(root,i),type)) return found;
  return nullptr;
}
void collect(lv_obj_t *root,std::vector<lv_obj_t *> &fields) {
  if(lv_obj_check_type(root,&lv_textarea_class)) fields.push_back(root);
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) collect(lv_obj_get_child(root,i),fields);
}
void click(const char *text) {
  auto *button=findButton(lv_layer_top(),text); if(!button) button=findButton(lv_screen_active(),text);
  if(!button) std::cerr<<"Missing button: "<<text<<"\n";
  CHECK(button); CHECK(!lv_obj_has_state(button,LV_STATE_DISABLED));
  lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);
}
void snapshot(lv_display_t *display,const char *path) {
  lv_obj_update_layout(lv_screen_active());lv_obj_update_layout(lv_layer_top());lv_refr_now(display);
  auto *image=SDL_CreateRGBSurfaceWithFormat(0,800,480,32,SDL_PIXELFORMAT_ARGB8888);
  auto *renderer=static_cast<SDL_Renderer *>(lv_sdl_window_get_renderer(display));
  if(image&&SDL_RenderReadPixels(renderer,nullptr,SDL_PIXELFORMAT_ARGB8888,image->pixels,image->pitch)==0) SDL_SaveBMP(image,path);
  if(image) SDL_FreeSurface(image);
}
int main() {
  lv_init(); lv_tick_set_cb([](){return panelTestNow;}); auto *display=lv_sdl_window_create(800,480); lv_sdl_mouse_create();
  ExecutionClient client; ExecutionServer server; Transport clientTx,serverTx; Wire incoming,outgoing;
  ExecutionCalibration cal; cal.rateUlPerSecond[0]=20000;cal.rateUlPerSecond[1]=20000;cal.count=2;
  cal.heights[0].ml=5;cal.heights[0].steps=-100;cal.heights[1].ml=100;cal.heights[1].steps=-30; CHECK(server.setCalibration(cal));
  unsigned writes=0;
  server.setPersistence([](void *context,const ExecutionCalibration &){++*static_cast<unsigned *>(context);return true;},&writes);
  int physical=-40; uint32_t pumped[2]={};
  PanelApp app(client); app.begin();
  auto run=[&](unsigned count) {
    while(count--) {
      client.tick(panelTestNow,123+panelTestNow,clientTx); clientTx.transmit(incoming);
      serverTx.receive(incoming,panelTestNow,[&](const Packet &p,uint32_t at){server.handle(p,at,physical>=0,serverTx);});
      physical+=server.tick(panelTestNow,physical>=0,serverTx); if(server.pump()) ++pumped[server.pump()-1];
      serverTx.transmit(outgoing);
      clientTx.receive(outgoing,panelTestNow,[&](const Packet &p,uint32_t at){client.handle(p,at,clientTx);app.packet(p);});
      app.poll(panelTestNow,0); if(panelTestNow%5==0) lv_timer_handler(); ++panelTestNow;
    }
  };
  run(1000); snapshot(display,"/tmp/smart-mixer-panel-main.bmp"); CHECK(client.ready()&&client.calibrationKnown()); CHECK(writes==0);
  click("Сервисный режим");click("Состояние");click("Подготовить память");click("Выполнить");run(1500);CHECK(LittleFS.formatted);
  click("Найти верхний ноль");click("Выполнить");run(1500);CHECK(client.homed());
  click(LV_SYMBOL_LEFT);click("Добавить рецепт");
  std::vector<lv_obj_t *> fields; collect(lv_screen_active(),fields);
  // The editor's name is the only textarea with a 32-character limit.
  lv_obj_t *name=nullptr;
  for(auto *field:fields) if(lv_textarea_get_max_length(field)==32) name=field;
  CHECK(name);lv_obj_send_event(name,LV_EVENT_CLICKED,nullptr);
  auto *keyboard=findClass(lv_layer_top(),&lv_keyboard_class);CHECK(keyboard);
  auto *edit=lv_keyboard_get_textarea(keyboard);CHECK(edit);
  lv_buttonmatrix_set_selected_button(keyboard,0);lv_obj_send_event(keyboard,LV_EVENT_VALUE_CHANGED,nullptr);
  CHECK(!strcmp(lv_textarea_get_text(edit),"й"));
  click("Аа");lv_textarea_set_text(edit,"");lv_buttonmatrix_set_selected_button(keyboard,0);lv_obj_send_event(keyboard,LV_EVENT_VALUE_CHANGED,nullptr);
  CHECK(!strcmp(lv_textarea_get_text(edit),"Й"));
  run(50);snapshot(display,"/tmp/smart-mixer-panel-keyboard.bmp");
  lv_area_t keyboardArea;lv_obj_get_coords(keyboard,&keyboardArea);CHECK(keyboardArea.y1>=0&&keyboardArea.y2<480);
  lv_textarea_set_text(edit,"Тестовый рецепт");lv_buttonmatrix_set_selected_button(keyboard,35);lv_obj_send_event(keyboard,LV_EVENT_VALUE_CHANGED,nullptr);
  run(20);CHECK(!strcmp(lv_textarea_get_text(name),"Тестовый рецепт"));
  snapshot(display,"/tmp/smart-mixer-panel-editor.bmp");
  // Numeric commit uses the real NumericInput INSERT filter and value reader.
  auto *editor=lv_obj_get_parent(name);std::vector<lv_obj_t *> editorFields;collect(editor,editorFields);CHECK(editorFields.size()==3);
  lv_obj_send_event(editorFields[1],LV_EVENT_CLICKED,nullptr);keyboard=findClass(lv_layer_top(),&lv_keyboard_class);CHECK(keyboard);
  lv_textarea_set_text(lv_keyboard_get_textarea(keyboard),"20");click("Готово");run(20);
  lv_textarea_set_text(editorFields[2],"20");click("Сохранить рецепт");run(1000);
  CHECK(!LittleFS.files.empty());PanelFiles files;PanelCatalog stored(files);std::string error;CHECK(stored.load(error));CHECK(stored.data().recipes.size()==1);
  CHECK(stored.data().recipes[0].ml1==20&&stored.data().recipes[0].name=="Тестовый рецепт");
  // Actual UI recipe confirmation -> UART -> pumps -> homing -> DONE.
  click("Приготовить");click("Подтвердить");run(5000);CHECK(pumped[0]==1000&&pumped[1]==1000);CHECK(!client.busy()&&physical==0);
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");click("Калибровать");run(1500);CHECK(server.pump()==1);
  click("Жидкость пошла");run(2000);CHECK(server.pump()==0);CHECK(stored.load(error));CHECK(stored.data().primeMs[0]>=1000);
  click("Прокачать");run(300);CHECK(server.pump()==1);
  // Opening a text editor during pumping must keep an operational STOP button.
  std::vector<lv_obj_t *> careFields; // channel name has 24-character maximum
  fields.clear();collect(lv_screen_active(),fields);lv_obj_t *channel=nullptr;
  for(auto *field:fields) if(lv_textarea_get_max_length(field)==24) channel=field;
  CHECK(channel);lv_obj_send_event(channel,LV_EVENT_CLICKED,nullptr);CHECK(findClass(lv_layer_top(),&lv_keyboard_class));
  click("Стоп");run(1000);CHECK(server.pump()==0);click("Отмена");run(20);
  CHECK(writes==0);CHECK(stored.load(error));CHECK(stored.data().recipes.size()==1);
  click(LV_SYMBOL_LEFT);click("Сервисный режим");
  auto *tabs=findClass(lv_screen_active(),&lv_tabview_class);CHECK(tabs);lv_tabview_set_active(tabs,2,LV_ANIM_OFF);
  fields.clear();collect(lv_screen_active(),fields);lv_obj_t *mass=nullptr;
  for(auto *field:fields) if(lv_textarea_get_max_length(field)==7) mass=field;
  CHECK(mass);lv_obj_send_event(mass,LV_EVENT_CLICKED,nullptr);keyboard=findClass(lv_layer_top(),&lv_keyboard_class);CHECK(keyboard);
  lv_textarea_set_text(lv_keyboard_get_textarea(keyboard),"40,00");click("Готово");run(20);
  CHECK(!strcmp(lv_textarea_get_text(mass),"40.00"));
  click("Сохранить");click("Выполнить");run(2000);CHECK(writes==1);CHECK(client.rateUlPerSecond(1)==2000);
  click("Начать уровни");click("Выполнить");run(4000);CHECK(server.heightActive()&&!server.busy());CHECK(writes==2);
  lv_tabview_set_active(tabs,1,LV_ANIM_OFF);click("Вниз");run(1500);CHECK(physical==-10);
  lv_tabview_set_active(tabs,2,LV_ANIM_OFF);click("Точка и ещё 5 мл");run(4000);
  CHECK(server.heightActive()&&!server.busy());CHECK(writes==3);CHECK(client.calibrationKnown()&&client.heightCount()==1);
  click("Завершить уровни");run(1500);CHECK(!server.heightActive());CHECK(writes==3);
  CHECK(stored.load(error)&&stored.data().recipes.size()==1);
  snapshot(display,"/tmp/smart-mixer-panel-calibration.bmp");
  lv_sdl_quit();lv_deinit();std::cout<<"Panel UI/storage/UART integration passed\n";
}
