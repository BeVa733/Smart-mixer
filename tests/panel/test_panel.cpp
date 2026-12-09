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
  if(root==lv_screen_active() || root==lv_layer_top()) lv_obj_update_layout(root);
  if(!lv_obj_is_visible(root)) return nullptr;
  if(lv_obj_has_flag(root,LV_OBJ_FLAG_CLICKABLE)) {
    auto *label=lv_obj_get_child(root,0);
    if(label&&lv_obj_is_visible(label)&&lv_obj_check_type(label,&lv_label_class)&&!strcmp(lv_label_get_text(label),name)) return root;
  }
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) if(auto *found=findButton(lv_obj_get_child(root,i),name)) return found;
  return nullptr;
}
lv_obj_t *findClass(lv_obj_t *root,const lv_obj_class_t *type) {
  if(root==lv_screen_active() || root==lv_layer_top()) lv_obj_update_layout(root);
  if(!lv_obj_is_visible(root)) return nullptr;
  if(lv_obj_check_type(root,type)) return root;
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) if(auto *found=findClass(lv_obj_get_child(root,i),type)) return found;
  return nullptr;
}
void collect(lv_obj_t *root,std::vector<lv_obj_t *> &fields) {
  if(!lv_obj_is_visible(root)) return;
  if(lv_obj_check_type(root,&lv_textarea_class)) fields.push_back(root);
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) collect(lv_obj_get_child(root,i),fields);
}
bool visibleLabelContains(lv_obj_t *root,const char *text) {
  if(!lv_obj_is_visible(root)) return false;
  if(lv_obj_check_type(root,&lv_label_class) && strstr(lv_label_get_text(root),text)) return true;
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i)
    if(visibleLabelContains(lv_obj_get_child(root,i),text)) return true;
  return false;
}
void click(const char *text) {
  lv_obj_update_layout(lv_screen_active());lv_obj_update_layout(lv_layer_top());
  auto *button=findButton(lv_layer_top(),text); if(!button) button=findButton(lv_screen_active(),text);
  if(!button) std::cerr<<"Missing button: "<<text<<"\n";
  CHECK(button); CHECK(!lv_obj_has_state(button,LV_STATE_DISABLED));
  lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);
}
lv_obj_t *dropdown(const char *prefix) {
  lv_obj_update_layout(lv_screen_active());
  std::vector<lv_obj_t *> stack{lv_screen_active()};
  while(!stack.empty()) {
    auto *o=stack.back();stack.pop_back();if(!lv_obj_is_visible(o)) continue;
    if(lv_obj_check_type(o,&lv_dropdown_class) && !strncmp(lv_dropdown_get_options(o),prefix,strlen(prefix))) return o;
    for(unsigned i=0;i<lv_obj_get_child_count(o);++i) stack.push_back(lv_obj_get_child(o,i));
  }
  CHECK(false);return nullptr;
}
void choose(lv_obj_t *o,unsigned index) { lv_dropdown_set_selected(o,index);lv_obj_send_event(o,LV_EVENT_VALUE_CHANGED,nullptr); }
void snapshot(lv_display_t *display,const char *path) {
  lv_obj_update_layout(lv_screen_active());lv_obj_update_layout(lv_layer_top());lv_refr_now(display);
  auto *image=SDL_CreateRGBSurfaceWithFormat(0,800,480,32,SDL_PIXELFORMAT_ARGB8888);
  auto *renderer=static_cast<SDL_Renderer *>(lv_sdl_window_get_renderer(display));
  if(image&&SDL_RenderReadPixels(renderer,nullptr,SDL_PIXELFORMAT_ARGB8888,image->pixels,image->pitch)==0) SDL_SaveBMP(image,path);
  if(image) SDL_FreeSurface(image);
}
int main() {
  lv_init();auto *display=lv_sdl_window_create(800,480);
  // SDL installs its own clock during window creation; restore the simulated panel clock afterwards.
  lv_tick_set_cb([](){return panelTestNow;});lv_sdl_mouse_create();
  ExecutionClient client; ExecutionServer server; Transport clientTx,serverTx; Wire incoming,outgoing;
  ExecutionCalibration cal; cal.rateUlPerSecond[0]=20000;cal.rateUlPerSecond[1]=20000;cal.rateUlPerSecond[2]=20000;cal.count=2;
  cal.heights[0].ml=5;cal.heights[0].steps=-100;cal.heights[1].ml=100;cal.heights[1].steps=-30; CHECK(server.setCalibration(cal));
  unsigned writes=0;
  server.setPersistence([](void *context,const ExecutionCalibration &){++*static_cast<unsigned *>(context);return true;},&writes);
  int physical=-40; uint32_t pumped[3]={}; bool forceNoLimit=false;std::vector<unsigned> pumpOrder;unsigned lastPump=0;
  server.begin(0,false);
  PanelApp app(client); app.begin();
  auto run=[&](unsigned count) {
    while(count--) {
      client.tick(panelTestNow,123+panelTestNow,clientTx); clientTx.transmit(incoming);
      serverTx.receive(incoming,panelTestNow,[&](const Packet &p,uint32_t at){server.handle(p,at,!forceNoLimit && physical>=0,serverTx);});
      physical+=server.tick(panelTestNow,!forceNoLimit && physical>=0,serverTx); if(server.pump()) ++pumped[server.pump()-1];
      if(server.pump() && server.pump()!=lastPump) pumpOrder.push_back(server.pump());
      lastPump=server.pump();
      serverTx.transmit(outgoing);
      clientTx.receive(outgoing,panelTestNow,[&](const Packet &p,uint32_t at){client.handle(p,at,clientTx);app.packet(p);});
      app.poll(panelTestNow,0,&clientTx); if(panelTestNow%5==0) lv_timer_handler(); ++panelTestNow;
    }
  };
  run(1000); snapshot(display,"/tmp/smart-mixer-panel-main.bmp"); CHECK(client.ready()&&client.calibrationKnown()); CHECK(writes==0);
  if(findButton(lv_layer_top(),"Понятно")) click("Понятно");
  snapshot(display,"/tmp/smart-mixer-panel-main.bmp");
  click("Сервисный режим");snapshot(display,"/tmp/smart-mixer-panel-service-pumps.bmp");
  auto *initialTabs=findClass(lv_screen_active(),&lv_tabview_class);CHECK(initialTabs);
  lv_tabview_set_active(initialTabs,1,LV_ANIM_OFF);run(20);snapshot(display,"/tmp/smart-mixer-panel-service-motion.bmp");
  click("Состояние");
  CHECK(visibleLabelContains(lv_screen_active(),"ESP32 reset=HOST (0)"));
  CHECK(visibleLabelContains(lv_screen_active(),"UART RX="));
  CHECK(visibleLabelContains(lv_screen_active(),"Arduino phase=IDLE"));
  click("Подготовить память");click("Выполнить");run(1500);CHECK(LittleFS.formatted);
  CHECK(client.homed());
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");click("Ингредиенты");
  auto *ingredientField=findClass(lv_screen_active(),&lv_textarea_class);CHECK(ingredientField);
  unsigned colorIndex=0;const uint32_t colors[]={0xE99A3A,0xF5EFE1,0xC93D50};
  for(const char *text:{"Сок","Вода","Сироп"}) {
    lv_textarea_set_text(ingredientField,text);auto *page=lv_obj_get_parent(ingredientField);bool selected=false;
    for(unsigned i=0;i<lv_obj_get_child_count(page);++i) {
      auto *o=lv_obj_get_child(page,i);
      if(lv_obj_check_type(o,&lv_button_class)&&reinterpret_cast<uintptr_t>(lv_obj_get_user_data(o))==colors[colorIndex]) { lv_obj_send_event(o,LV_EVENT_CLICKED,nullptr);selected=true;break; }
    }
    CHECK(selected);++colorIndex;click("Добавить");run(50);
  }
  CHECK(!findButton(lv_screen_active(),"Новый"));CHECK(!findButton(lv_screen_active(),"Удалить"));
  click("Сок");CHECK(findButton(lv_screen_active(),"Сохранить изменения"));CHECK(!findButton(lv_screen_active(),"Добавить"));
  lv_textarea_set_text(ingredientField,"Сок яблочный");click("Сохранить изменения");run(50);
  CHECK(findButton(lv_screen_active(),"Добавить"));
  click("Вода");click("Отмена");CHECK(!strcmp(lv_textarea_get_text(ingredientField),""));
  CHECK(findButton(lv_screen_active(),"Добавить"));
  snapshot(display,"/tmp/smart-mixer-panel-ingredients.bmp");
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");
  const unsigned loaded[]={3,1,2};
  for(unsigned pump=0;pump<3;++pump) { choose(dropdown("Насос"),pump);choose(dropdown("Не выбран"),loaded[pump]);click("Назначить");run(50); }
  CHECK(!findButton(lv_screen_active(),"Калибровать"));
  snapshot(display,"/tmp/smart-mixer-panel-care.bmp");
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
  auto *editor=lv_obj_get_parent(name);std::vector<lv_obj_t *> editorFields;collect(editor,editorFields);CHECK(editorFields.size()==4);
  lv_obj_send_event(editorFields[1],LV_EVENT_CLICKED,nullptr);keyboard=findClass(lv_layer_top(),&lv_keyboard_class);CHECK(keyboard);
  lv_textarea_set_text(lv_keyboard_get_textarea(keyboard),"10");click("Готово");run(20);
  lv_textarea_set_text(editorFields[2],"20");lv_textarea_set_text(editorFields[3],"30");
  std::vector<lv_obj_t *> selectors;
  for(unsigned i=0;i<lv_obj_get_child_count(editor);++i) if(lv_obj_check_type(lv_obj_get_child(editor,i),&lv_dropdown_class)) selectors.push_back(lv_obj_get_child(editor,i));
  CHECK(selectors.size()==5);for(unsigned i=0;i<3;++i) choose(selectors[i],i+1);choose(selectors[3],5);
  snapshot(display,"/tmp/smart-mixer-panel-editor.bmp");
  click("Сохранить рецепт");run(500);
  CHECK(!LittleFS.files.empty());PanelFiles files;PanelCatalog stored(files);std::string error;CHECK(stored.load(error));CHECK(stored.data().recipes.size()==1);
  CHECK(stored.data().recipes[0].ml1==10&&stored.data().recipes[0].ml3==30&&stored.data().recipes[0].firstPump==3&&stored.data().recipes[0].reverseOrder);
  CHECK(stored.data().recipes[0].ingredientIds[0]==1 && stored.data().ingredients.size()==3);
  for(unsigned i=0;i<3;++i) CHECK(stored.data().ingredients[i].color==colors[i]);
  // The phone changes the actual PanelApp catalog, then refreshes the on-screen cards.
  click(LV_SYMBOL_LEFT);click("Подключить телефон");run(20);
  snapshot(display,"/tmp/smart-mixer-panel-phone.bmp");
  CHECK(findButton(lv_screen_active(),"Выключить Wi-Fi"));
  auto phoneGet=app.phoneRequest({"GET","/api/catalog",""});CHECK(phoneGet.status==200);
  CHECK(phoneGet.body.find("\"editable\":true")!=std::string::npos);
  auto phonePost=[&](const std::string &path,const std::string &fields){
    CHECK(stored.load(error));
    return app.phoneRequest({"POST",path,"revision="+std::to_string(stored.revision())+"&"+fields+(path=="/api/ingredient/save" ? "&color=%236CB6AE" : "")});
  };
  CHECK(phonePost("/api/ingredient/save","id=0&name=Phone").changed);
  CHECK(stored.load(error)&&stored.data().ingredients.size()==4);
  CHECK(phonePost("/api/recipe/save","id=0&name=PhoneRecipe&ml1=10&ml2=0&ml3=0&ingredient1=4&ingredient2=0&ingredient3=0&first=1&reverse=0&layered=0").changed);
  click("Выключить Wi-Fi");run(20);CHECK(findButton(lv_screen_active(),"Включить Wi-Fi"));
  click(LV_SYMBOL_LEFT);click("Приготовить\nнапиток");CHECK(findButton(lv_screen_active(),"PhoneRecipe"));
  CHECK(phonePost("/api/recipe/delete","id=2").changed);CHECK(phonePost("/api/ingredient/delete","id=4").changed);
  click(LV_SYMBOL_LEFT);click("Добавить рецепт");
  CHECK(phonePost("/api/ingredient/save","id=0&name=BlockedByEditor").status==423);
  click(LV_SYMBOL_LEFT);click("Приготовить\nнапиток");
  snapshot(display,"/tmp/smart-mixer-panel-recipes.bmp");
  // Removing a required channel blocks cooking, without any pump starting.
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");choose(dropdown("Насос"),1);choose(dropdown("Не выбран"),0);click("Назначить");run(50);
  click(LV_SYMBOL_LEFT);click("Приготовить\nнапиток");click("Тестовый рецепт");click("Приготовить");
  CHECK(findButton(lv_layer_top(),"Понятно"));CHECK(!findButton(lv_layer_top(),"Подтвердить"));
  run(500);CHECK(pumped[0]==0&&pumped[1]==0&&pumped[2]==0);click("Понятно");
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");choose(dropdown("Насос"),1);choose(dropdown("Не выбран"),1);click("Назначить");run(50);
  // A late assignment change must also be checked at confirmation, not only on opening it.
  auto *assign=findButton(lv_screen_active(),"Назначить");auto *pumpSelector=dropdown("Насос");auto *ingredientSelector=dropdown("Не выбран");
  click(LV_SYMBOL_LEFT);click("Приготовить\nнапиток");click("Тестовый рецепт");click("Приготовить");
  choose(pumpSelector,1);choose(ingredientSelector,0);lv_obj_send_event(assign,LV_EVENT_CLICKED,nullptr);
  click("Подтвердить");CHECK(findButton(lv_layer_top(),"Понятно"));run(500);
  CHECK(pumped[0]==0&&pumped[1]==0&&pumped[2]==0);click("Понятно");
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");choose(dropdown("Насос"),1);choose(dropdown("Не выбран"),1);click("Назначить");run(50);
  // Actual UI confirmation -> automatic pump mapping -> UART -> homing -> DONE.
  click(LV_SYMBOL_LEFT);click("Приготовить\nнапиток");click("Тестовый рецепт");
  snapshot(display,"/tmp/smart-mixer-panel-recipe-details.bmp");
  click("Приготовить");click("Подтвердить");run(6000);
  CHECK(pumped[0]==1500&&pumped[1]==500&&pumped[2]==1000);CHECK(!client.busy()&&physical==0);
  CHECK(pumpOrder.size()==3 && pumpOrder[0]==1 && pumpOrder[1]==3 && pumpOrder[2]==2);
  // Trace calibration moved to Service / Traces.
  click(LV_SYMBOL_LEFT);click("Сервисный режим");
  auto *tabs=findClass(lv_screen_active(),&lv_tabview_class);CHECK(tabs);lv_tabview_set_active(tabs,4,LV_ANIM_OFF);run(20);
  choose(dropdown("Насос"),2);click("Калибровать");run(1500);CHECK(server.pump()==3);
  click("Жидкость пошла");run(2000);CHECK(server.pump()==0);CHECK(stored.load(error));CHECK(stored.data().primeMs[2]>=1000);
  click(LV_SYMBOL_LEFT);click("Прокачка и промывка");choose(dropdown("Насос"),2);
  click("Прокачать");run(300);CHECK(server.pump()==3);
  CHECK(phonePost("/api/ingredient/save","id=0&name=BlockedByPump").status==423);
  // Opening a text editor during pumping must keep an operational STOP button.
  click("Ингредиенты");auto *channel=findClass(lv_screen_active(),&lv_textarea_class);CHECK(channel);
  lv_obj_send_event(channel,LV_EVENT_CLICKED,nullptr);CHECK(findClass(lv_layer_top(),&lv_keyboard_class));
  click("Стоп");run(1000);CHECK(server.pump()==0);click("Отмена");run(20);
  CHECK(writes==0);CHECK(stored.load(error));CHECK(stored.data().recipes.size()==1);
  click(LV_SYMBOL_LEFT);click("Сервисный режим");
  tabs=findClass(lv_screen_active(),&lv_tabview_class);CHECK(tabs);lv_tabview_set_active(tabs,2,LV_ANIM_OFF);run(20);
  choose(dropdown("Насос"),2);
  fields.clear();collect(lv_screen_active(),fields);lv_obj_t *mass=nullptr;
  for(auto *field:fields) if(lv_textarea_get_max_length(field)==7) mass=field;
  CHECK(mass);lv_obj_send_event(mass,LV_EVENT_CLICKED,nullptr);keyboard=findClass(lv_layer_top(),&lv_keyboard_class);CHECK(keyboard);
  lv_textarea_set_text(lv_keyboard_get_textarea(keyboard),"40,00");click("Готово");run(20);
  CHECK(!strcmp(lv_textarea_get_text(mass),"40.00"));
  click("Сохранить");click("Выполнить");run(2000);CHECK(writes==1);CHECK(client.rateUlPerSecond(3)==2000);
  click("Начать уровни");click("Выполнить");run(4000);CHECK(server.heightActive()&&!server.busy());CHECK(writes==2);
  lv_tabview_set_active(tabs,1,LV_ANIM_OFF);run(20);click("Вниз");run(1500);CHECK(physical==-10);
  lv_tabview_set_active(tabs,2,LV_ANIM_OFF);run(20);click("Точка и ещё 5 мл");run(4000);
  CHECK(server.heightActive()&&!server.busy());CHECK(writes==3);CHECK(client.calibrationKnown()&&client.heightCount()==1);
  // Physical rotation and SW use the same calibration table and update the real panel.
  CHECK(server.encoderTurn(1)); run(8); CHECK(physical==-2);
  CHECK(server.requestHeightMark()); run(1500); CHECK(server.busy() && client.busy());
  run(3000); CHECK(client.ready() && client.heightCount()==2 && client.heights()[1].steps==-2);
  CHECK(writes==4);
  click("Завершить уровни");run(1500);CHECK(!server.heightActive());CHECK(writes==4);
  CHECK(stored.load(error)&&stored.data().recipes.size()==1);
  snapshot(display,"/tmp/smart-mixer-panel-calibration.bmp");
  // Homing failure creates an opaque, non-dismissable service screen.
  CHECK(client.requestHome()); forceNoLimit=true; run(33000);
  CHECK(server.maintenanceRequired() && client.maintenanceRequired());
  CHECK(phonePost("/api/ingredient/save","id=0&name=BlockedByFault").status==423);
  CHECK(!client.requestRunFor(3,1000));
  // Direct callbacks cannot bypass the hardware fault, even below the overlay.
  const auto savedPumped=pumped[2];
  CHECK(!client.requestRunFor(3,1000)); client.requestStop(); run(1500);
  CHECK(server.maintenanceRequired() && pumped[2]==savedPumped);
  lv_obj_update_layout(lv_layer_top());
  auto *overlay=lv_obj_get_child(lv_layer_top(),-1); CHECK(overlay);
  lv_area_t overlayArea;lv_obj_get_coords(overlay,&overlayArea);

  CHECK(overlayArea.x1==0 && overlayArea.y1==0 && overlayArea.x2==799 && overlayArea.y2==479);
  snapshot(display,"/tmp/smart-mixer-panel-maintenance.bmp");
  // A controller reboot after service clears the fault only from a new valid status.
  server=ExecutionServer(); serverTx.clearPending(); physical=0; forceNoLimit=false; server.begin(panelTestNow,true);
  run(6500); CHECK(client.ready() && client.homed() && !client.maintenanceRequired());
  // Stress the complete 32-recipe / 64-ingredient UI repeatedly without growing bindings.
  lv_obj_clean(lv_screen_active());lv_obj_clean(lv_layer_top());
  MixerUi many;many.create(nullptr,nullptr);std::vector<Ingredient> ingredients;std::vector<Recipe> recipes;
  for(unsigned i=1;i<=64;++i) { Ingredient item;item.id=i;item.name="Ингредиент "+std::to_string(i);ingredients.push_back(item); }
  for(unsigned i=1;i<=32;++i) { Recipe r;r.id=i;r.name="Рецепт "+std::to_string(i);r.ml1=20;r.ingredientIds[0]=1;recipes.push_back(r); }
  const uint32_t assigned[]={1,2,3};many.setIngredients(ingredients,assigned);many.setRecipes(recipes);many.showRecipes();
  for(unsigned i=0;i<10;++i) { many.setIngredients(ingredients,assigned);many.setRecipes(recipes); }
  // Actual LVGL pointer swipes must reveal the fourth recipe, without a click.
  auto *first=findButton(lv_screen_active(),"Рецепт 1");CHECK(first);
  auto *carousel=lv_obj_get_parent(lv_obj_get_parent(first));
  CHECK(lv_obj_get_scroll_dir(carousel)==LV_DIR_HOR);
  CHECK(lv_obj_get_scroll_snap_x(carousel)==LV_SCROLL_SNAP_START);
  std::vector<Recipe> four(recipes.begin(),recipes.begin()+4);many.setRecipes(four);many.showRecipes();
  snapshot(display,"/tmp/smart-mixer-panel-cards.bmp");

  CHECK(!findButton(lv_screen_active(),"Рецепт 4"));
  struct Pointer { int x=0,y=270;bool pressed=false; } pointer;
  auto *input=lv_indev_create();lv_indev_set_type(input,LV_INDEV_TYPE_POINTER);lv_indev_set_display(input,display);
  lv_indev_set_user_data(input,&pointer);lv_indev_set_mode(input,LV_INDEV_MODE_EVENT);
  lv_indev_set_read_cb(input,[](lv_indev_t *device,lv_indev_data_t *data){
    const auto *p=static_cast<Pointer *>(lv_indev_get_user_data(device));data->point.x=p->x;data->point.y=p->y;
    data->state=p->pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  });
  auto idleUi=[&](unsigned ms){for(unsigned i=0;i<ms;++i) { ++panelTestNow;if(panelTestNow%5==0) lv_timer_handler(); }};
  auto swipe=[&](int from,int to){
    pointer.x=from;pointer.pressed=true;lv_indev_read(input);idleUi(20);
    for(int i=1;i<=30;++i) { pointer.x=from+(to-from)*i/30;lv_indev_read(input);idleUi(12); }
    pointer.pressed=false;lv_indev_read(input);idleUi(600);lv_obj_update_layout(lv_screen_active());
  };
  swipe(700,100);

  CHECK(lv_obj_get_scroll_x(carousel)==768 && lv_obj_get_scroll_y(carousel)==0);
  CHECK(findButton(lv_screen_active(),"Рецепт 4"));CHECK(!findButton(lv_screen_active(),"Рецепт 1"));
  snapshot(display,"/tmp/smart-mixer-panel-carousel-next.bmp");
  uint32_t checkedRecipe=0;
  many.setRecipeHandler([](void *context,RecipeAction action,const Recipe &r){if(action==RecipeAction::Check) *static_cast<uint32_t *>(context)=r.id;},&checkedRecipe);
  click("Рецепт 4");click("Приготовить");CHECK(checkedRecipe==4);click("Отмена");many.showRecipes();
  swipe(100,700);CHECK(lv_obj_get_scroll_x(carousel)==0);CHECK(findButton(lv_screen_active(),"Рецепт 1"));
  many.setRecipes(recipes);lv_obj_scroll_to_x(carousel,10*768,LV_ANIM_OFF);idleUi(20);
  CHECK(findButton(lv_screen_active(),"Рецепт 32"));click("Рецепт 32");click("Приготовить");CHECK(checkedRecipe==32);click("Отмена");many.showRecipes();
  // Shrinking a catalog while at its end must not leave the carousel on a blank page.
  many.setRecipes(four);lv_obj_update_layout(lv_screen_active());CHECK(lv_obj_get_scroll_x(carousel)==768);
  CHECK(findButton(lv_screen_active(),"Рецепт 4"));
  many.setRecipes({});many.setRecipes(recipes);lv_obj_scroll_to_x(carousel,0,LV_ANIM_OFF);lv_indev_delete(input);
  lv_mem_monitor_t memory;lv_mem_monitor(&memory);CHECK(memory.free_size>24000);
  std::cout<<"LVGL free after full catalogs: "<<memory.free_size<<" bytes\n";
  std::vector<Ingredient> previewIngredients;
  for(unsigned i=0;i<3;++i) { Ingredient item;item.id=i+1;item.name="Preview";item.color=colors[2-i];previewIngredients.push_back(item); }
  std::vector<Recipe> previewRecipes;
  for(unsigned i=0;i<3;++i) {
    Recipe r;r.id=i+1;r.name=i==0 ? "Ягодный" : i==1 ? "Три слоя" : "Цитрусовый";
    r.ml1=i==0 ? 20 : i==1 ? 15 : 10;r.ml2=i==0 ? 30 : i==1 ? 15 : 10;r.ml3=i==0 ? 0 : i==1 ? 20 : 30;
    for(unsigned j=0;j<3;++j) r.ingredientIds[j]=j+1;
    r.firstPump=i==1 ? 3 : 1;r.layered=i!=2;previewRecipes.push_back(r);
  }
  many.setIngredients(previewIngredients,assigned);many.setRecipes(previewRecipes);many.showRecipes();idleUi(50);
  snapshot(display,"/tmp/smart-mixer-glass-preview.bmp");
  // Authorised firmware migration clears legacy ingredients once, in PanelApp,
  // preserving recipes/volumes and calibration times without relinking reused IDs.
  lv_obj_clean(lv_screen_active());lv_obj_clean(lv_layer_top());LittleFS.files.clear();
  const std::string body="7\nSMART_MIXER_INGREDIENTS 1\n1 Old\nSMART_MIXER_RECIPES 5\n1 20 0 0 1 0 1 1 0 0 Keep\nSMART_MIXER_CHANNELS 4\n1 1.25 1\n2 0.00 0\n3 0.00 0\n";
  uint32_t crc=UINT32_MAX;for(unsigned char byte:body) { crc^=byte;for(unsigned i=0;i<8;++i) crc=(crc>>1)^((crc&1)?0xEDB88320UL:0); }
  char header[64];snprintf(header,sizeof(header),"SMART_MIXER_PANEL 1 %08lX\n",static_cast<unsigned long>(crc^UINT32_MAX));LittleFS.files["/catalog-a.txt"]=header+body;
  PanelApp upgraded(client);upgraded.begin();
  CHECK(upgraded.phoneRequest({"POST","/api/ingredient/save","revision=7&id=0&name=Blocked&color=%23123456"}).status==423);
  upgraded.poll(panelTestNow,0);CHECK(stored.load(error)&&!stored.ingredientResetPending()&&stored.revision()==8);
  CHECK(stored.data().ingredients.empty()&&stored.data().recipes[0].ml1==20&&stored.data().recipes[0].ingredientIds[0]==0&&stored.data().primeMs[0]==1250);
  CHECK(upgraded.phoneRequest({"POST","/api/ingredient/save","revision=8&id=0&name=New&color=%23123456"}).changed);
  CHECK(stored.load(error)&&stored.data().ingredients[0].color==0x123456);
  lv_obj_clean(lv_screen_active());lv_obj_clean(lv_layer_top());PanelApp restarted(client);restarted.begin();restarted.poll(panelTestNow,0);
  CHECK(stored.load(error)&&stored.data().ingredients.size()==1&&!stored.ingredientResetPending());
  lv_sdl_quit();lv_deinit();std::cout<<"Panel UI/storage/UART integration passed\n";
}
