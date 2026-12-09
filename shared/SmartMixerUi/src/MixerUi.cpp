#include "MixerUi.h"
#include "UiTheme.h"
#include "RecipeGlass.h"
#include <stdio.h>
#include <initializer_list>
LV_FONT_DECLARE(mixer_font_16);
LV_FONT_DECLARE(mixer_font_title);
LV_IMAGE_DECLARE(menu_cocktail);
LV_IMAGE_DECLARE(menu_recipe);
LV_IMAGE_DECLARE(menu_care);
LV_IMAGE_DECLARE(menu_service);

namespace smart_mixer {
namespace {
const uint32_t ingredientColors[]={0xF5EFE1,0xF4C95D,0xE99A3A,0xE8673D,0xC93D50,0xE5A0AC,
                                   0x8B5EA8,0x4D86BB,0x6CB6AE,0x76A66B,0x805337,0x302A31};
void drawGlass(lv_layer_t *layer,const lv_area_t &area,const RecipeGlass &glass) {
  const int cx=(area.x1+area.x2)/2,top=area.y1+38,bottom=area.y1+222;
  auto edge=[&](int y){return cx-54+(y-top)*20/(bottom-top);};
  unsigned poured=0;
  for(unsigned i=0;i<glass.count;++i) {
    const int y2=area.y1+214-static_cast<int>(154*poured/glass.total);
    poured+=glass.layers[i].ml;
    const int y1=area.y1+214-static_cast<int>(154*poured/glass.total);
    if(y2<=y1) continue;
    const int l1=edge(y1),l2=edge(y2),r1=2*cx-l1,r2=2*cx-l2;
    lv_draw_triangle_dsc_t d;lv_draw_triangle_dsc_init(&d);d.bg_color=lv_color_hex(glass.layers[i].color);d.bg_opa=LV_OPA_COVER;
    d.p[0]={static_cast<lv_value_precise_t>(l1),static_cast<lv_value_precise_t>(y1)};
    d.p[1]={static_cast<lv_value_precise_t>(l2),static_cast<lv_value_precise_t>(y1)};
    d.p[2]={static_cast<lv_value_precise_t>(l2),static_cast<lv_value_precise_t>(y2)};lv_draw_triangle(layer,&d);
    d.p[0]={static_cast<lv_value_precise_t>(r1),static_cast<lv_value_precise_t>(y1)};
    d.p[1]={static_cast<lv_value_precise_t>(r2),static_cast<lv_value_precise_t>(y1)};
    d.p[2]={static_cast<lv_value_precise_t>(r2),static_cast<lv_value_precise_t>(y2)};lv_draw_triangle(layer,&d);
    // Cover the internal triangle edges with an opaque centre: no diagonal AA seam.
    lv_draw_rect_dsc_t fill;lv_draw_rect_dsc_init(&fill);fill.bg_color=d.bg_color;fill.bg_opa=LV_OPA_COVER;
    lv_area_t center={l2-1,y1,r2+1,y2};lv_draw_rect(layer,&fill,&center);
  }
  auto line=[&](int x1,int y1,int x2,int y2,int width,lv_opa_t opacity) {
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);d.color=lv_color_hex(0xE2EDF3);d.opa=opacity;d.width=width;d.round_start=d.round_end=1;
    d.p1={static_cast<lv_value_precise_t>(x1),static_cast<lv_value_precise_t>(y1)};d.p2={static_cast<lv_value_precise_t>(x2),static_cast<lv_value_precise_t>(y2)};
    lv_draw_line(layer,&d);
  };
  line(cx-58,top,cx+58,top,3,200);line(cx-58,top,cx-38,bottom,3,200);
  line(cx+58,top,cx+38,bottom,3,200);line(cx-38,bottom,cx+38,bottom,5,220);
  line(cx-47,top+24,cx-34,bottom-24,2,70);
}
// Fixed-size scrollable panel; its text label grows inside and never overlaps neighbours.
lv_obj_t *scrollBox(lv_obj_t *parent, int x, int y, int width, int height, lv_obj_t **text) {
  auto *box = lv_obj_create(parent);
  lv_obj_set_pos(box, x, y); lv_obj_set_size(box, width, height);
  lv_obj_set_style_pad_all(box, 8, 0);
  lv_obj_set_style_radius(box, 6, 0);
  lv_obj_set_style_bg_color(box, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_scroll_dir(box, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_AUTO);
  *text = lv_label_create(box);
  lv_obj_set_width(*text, lv_pct(100));
  lv_label_set_long_mode(*text, LV_LABEL_LONG_WRAP);
  return box;
}
lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, int width) {
  auto *o = lv_label_create(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_width(o, width);
  lv_label_set_text(o, text);
  return o;
}
void cancelButton(lv_obj_t *box, const char *title = "Отмена") {
  auto *cancel = lv_msgbox_add_footer_button(box, title);
  lv_obj_set_style_text_font(cancel, &mixer_font_16, 0);
  lv_obj_add_event_cb(cancel, [](lv_event_t *e) {
    lv_msgbox_close(static_cast<lv_obj_t *>(lv_event_get_user_data(e)));
  }, LV_EVENT_CLICKED, box);
}
}

lv_obj_t *MixerUi::button(lv_obj_t *p, const char *text, int x, int y,
                         int width, Action action, int pump, bool guarded) {
  auto *b = lv_button_create(p);
  lv_obj_set_style_text_font(b, &mixer_font_16, 0);
  lv_obj_set_pos(b, x, y); lv_obj_set_size(b, width, 48);
  auto *t = lv_label_create(b); lv_label_set_text(t, text); lv_obj_center(t);
  bindings_[count_] = {this, action, pump};
  lv_obj_add_event_cb(b, clicked, LV_EVENT_CLICKED, &bindings_[count_++]);
  if(guarded) controls_[controlCount_++] = b;
  return b;
}

void MixerUi::create(CommandHandler handler, void *context) {
  handler_ = handler; context_ = context;
  auto *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0xF7F7F9), 0);
  lv_obj_set_style_text_color(screen, lv_color_hex(0x20252C), 0);
  lv_obj_set_style_text_font(screen, &mixer_font_16, 0);
  tabs_ = lv_tabview_create(screen);
  lv_obj_set_style_text_font(tabs_, &mixer_font_16, 0);
  lv_obj_set_style_text_font(lv_tabview_get_tab_bar(tabs_), &mixer_font_16, 0);
  lv_obj_set_pos(tabs_, 0, 64); lv_obj_set_size(tabs_, 800, 416);
  lv_tabview_set_tab_bar_size(tabs_, 45);
  auto *pumps = lv_tabview_add_tab(tabs_, "Дозирование");
  auto *motion = lv_tabview_add_tab(tabs_, "Привод");
  auto *cal = lv_tabview_add_tab(tabs_, "Калибровка");
#ifdef SMART_MIXER_PANEL_UI
  auto *link=lv_tabview_add_tab(tabs_,"Связь / Журнал");
#else
  auto *link = lv_tabview_add_tab(tabs_, "USB / Журнал");
#endif
  for(auto *tab : {pumps, motion, cal, link}) lv_obj_set_style_pad_all(tab, 12, 0);
  for(int p = 1; p <= 3; ++p) {
    int x = (p - 1) * 258;
    pumpTitles_[p-1] = label(pumps, "", x, 0, 242);
    lv_label_set_long_mode(pumpTitles_[p-1], LV_LABEL_LONG_DOT);
    label(pumps, "Порция, мл", x, 38, 200);
    volume_[p-1].create(pumps, x, 70, 1, 1000, 50);
    button(pumps, "Налить", x, 135, 230, Action::Dose, p);
    button(pumps, "Вкл.", x, 198, 110, Action::PumpOn, p);
    button(pumps, "Выкл.", x + 120, 198, 110, Action::PumpOff, p);
  }
  label(motion, "Количество микрошагов", 0, 0, 755);
  steps_.create(motion, 0, 42, 1, 1000, 10);
  button(motion, "Вверх", 245, 42, 140, Action::Move, 1);
  button(motion, "Вниз", 400, 42, 140, Action::Move, -1);
  button(motion, "Найти верхний ноль", 0, 110, 265, Action::Home);
  button(motion, "Управлять энкодером", 285, 110, 245, Action::Encoder);
  button(motion, "Отключить энкодер", 545, 110, 210, Action::EncoderOff);
  pump_ = lv_dropdown_create(cal); lv_dropdown_set_options(pump_, "Насос 1\nНасос 2\nНасос 3");
  lv_dropdown_set_symbol(pump_, "v");
  lv_obj_set_style_text_font(pump_, &mixer_font_16, 0);
  lv_obj_set_style_text_font(lv_dropdown_get_list(pump_), &mixer_font_16, 0);
  lv_obj_set_pos(pump_, 0, 0); lv_obj_set_size(pump_, 170, 44);
  button(cal, "Прокачка", 185, 0, 135, Action::Prime);
  button(cal, "20 сек", 335, 0, 125, Action::Measure);
  button(cal, "50 мл", 475, 0, 120, Action::CheckDose);
  label(cal, "Масса воды после замера 20 секунд, г", 0, 65, 750);
  grams_.create(cal, 0, 100, 1, 99999, 2730, 2);
  button(cal, "Сохранить", 245, 100, 190, Action::SaveRate);
  // What Arduino has in EEPROM right now (refreshed by "Состояние" and level replies).
  eepromInfo_ = label(cal, "EEPROM: нажмите Состояние", 450, 98, 305);
  label(cal, "Общий уровень — налив выбранным насосом", 0, 162, 750);
  button(cal, "Начать уровни", 0, 190, 225, Action::HeightStart);
  button(cal, "Точка и ещё 5 мл", 240, 190, 225, Action::HeightMark);
  button(cal, "Завершить уровни", 480, 190, 245, Action::HeightStop);
  button(cal, "Показать уровни", 0, 252, 225, Action::HeightShow);
  button(cal, "Стереть уровни", 240, 252, 225, Action::HeightClear);
#ifdef SMART_MIXER_PANEL_UI
  label(link,"UART 19200 · автоматическое подключение",0,0,750);
  button(link,"Подготовить память",0,34,290,Action::StorageFormat,0,false);
#else
  label(link, "USB-порт (Linux)", 0, 0, 240);
  port_ = lv_textarea_create(link); lv_obj_set_pos(port_, 0, 34); lv_obj_set_size(port_, 290, 46);
  lv_textarea_set_one_line(port_, true); lv_textarea_set_max_length(port_, 127);
  lv_textarea_set_accepted_chars(port_, "/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.");
  lv_textarea_set_text(port_, "/dev/ttyACM0");
  button(link, "Подключить", 305, 34, 180, Action::Connect, 0, false);
  button(link, "Отключить", 500, 34, 230, Action::Disconnect, 0, false);
#endif
  connection_ = label(link, "Arduino не подключена", 0, 92, 750);
  lv_label_set_long_mode(connection_, LV_LABEL_LONG_DOT);
  label(link, "Состояние", 0, 120, 280);
  label(link, "Журнал (> отправлено, < ответ Arduino)", 300, 120, 460);
  statusBox_ = scrollBox(link, 0, 146, 288, 186, &status_);
  logBox_ = scrollBox(link, 300, 146, 460, 186, &log_);
  lv_label_set_text(status_, "Данные о состоянии пока не получены");
  lv_label_set_text(log_, "No replies yet.");
  lv_obj_remove_flag(link, LV_OBJ_FLAG_SCROLLABLE);
  createRecipePages(screen);
  createCarePage(screen);
  createIngredientsPage(screen);
#ifdef SMART_MIXER_PANEL_UI
  createPhonePage(screen);
#endif
  auto *trace=lv_tabview_add_tab(tabs_,"Трассы"); lv_obj_set_style_pad_all(trace,16,0);
  label(trace,"Пустая трасса: запустите насос и отметьте появление жидкости на выходе.",0,0,740);
  primePump_=lv_dropdown_create(trace);lv_obj_set_pos(primePump_,0,56);lv_obj_set_size(primePump_,220,48);
  lv_dropdown_set_options(primePump_,"Насос 1\nНасос 2\nНасос 3");lv_dropdown_set_symbol(primePump_,"v");
  lv_obj_set_style_text_font(lv_dropdown_get_list(primePump_),&mixer_font_16,0);
  lv_obj_add_event_cb(primePump_,[](lv_event_t *e){static_cast<MixerUi *>(lv_event_get_user_data(e))->updatePrimeInfo();},LV_EVENT_VALUE_CHANGED,this);
  button(trace,"Калибровать",240,56,200,Action::CalibratePrime);
  button(trace,"Жидкость пошла",460,56,250,Action::PrimeArrived);
  primeInfo_=label(trace,"",0,135,740);
  back_ = button(screen, LV_SYMBOL_LEFT, 16, 8, 48, Action::MainMenu, 0, false);
  lv_obj_set_style_text_font(lv_obj_get_child(back_, 0), &lv_font_montserrat_28, 0);
  statusButton_ = button(screen, "Состояние", 80, 8, 170, Action::Status, 0, false);
  stopButton_ = button(screen, "Стоп", 620, 8, 164, Action::Stop, 0, false);
  lv_obj_set_style_bg_color(stopButton_, lv_color_hex(0xBA384B), 0);
  ui_theme::button(back_); ui_theme::button(statusButton_);
  lv_obj_set_style_bg_color(screen,lv_color_hex(ui_theme::background),0);
  setConnection(false, false, "USB disconnected");
  refreshChannels();
  showMain();
}

void MixerUi::clicked(lv_event_t *e) {
  auto *b = static_cast<Binding *>(lv_event_get_user_data(e));
  b->ui->dispatch(b->action, b->pump);
}
void MixerUi::dispatch(Action a, int p) {
  if(a==Action::PhoneOpen) {
    if(phonePage_) showPage(phonePage_);
    if(handler_) handler_(context_,{a,0,0});
    return;
  }
  if(a==Action::PhoneOn||a==Action::PhoneOff) { if(handler_) handler_(context_,{a,0,0});return; }
  if(a == Action::MainMenu) { showMain(); return; }
  if(a == Action::Service) {
    if(cooking_) { showNotice("Сначала завершите или отмените приготовление"); return; }
    showPage(tabs_); return;
  }
  if(a == Action::Recipes) { showRecipes(); return; }
  if(a == Action::Care) {
    if(cooking_) { showNotice("Сначала завершите или отмените приготовление"); return; }
    showPage(care_); return;
  }
  if(a==Action::Ingredients) { showIngredients(); return; }
  if(a==Action::CancelIngredientEdit) { ingredientSaved();return; }
  if(a==Action::SaveIngredient || a==Action::RemoveIngredient) {
    if(!ingredientHandler_ || cooking_) return;
    Ingredient item;item.id=editingIngredientId_;item.name=lv_textarea_get_text(ingredientName_);item.color=ingredientColor_;
    auto first=item.name.find_first_not_of(' '),last=item.name.find_last_not_of(' ');
    item.name=first==std::string::npos ? "" : item.name.substr(first,last-first+1);
    if(a==Action::RemoveIngredient && !item.id) { showNotice("Выберите ингредиент");return; }
    if(a==Action::RemoveIngredient) {
      auto *box=lv_msgbox_create(nullptr);lv_obj_set_style_text_font(box,&mixer_font_16,0);
      lv_msgbox_add_title(box,"Удалить ингредиент?");lv_msgbox_add_text(box,item.name.c_str());cancelButton(box);
      auto *ok=lv_msgbox_add_footer_button(box,"Удалить");lv_obj_set_user_data(ok,box);
      // A confirmed deletion uses an immutable ID, even if the list later refreshes.
      lv_obj_set_user_data(box,reinterpret_cast<void *>(static_cast<uintptr_t>(item.id)));
      lv_obj_add_event_cb(ok,[](lv_event_t *e){
        auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));auto *box=static_cast<lv_obj_t *>(lv_obj_get_user_data(lv_event_get_target_obj(e)));
        Ingredient target;target.id=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(box)));
        lv_msgbox_close(box);self->ingredientHandler_(self->ingredientContext_,IngredientAction::Remove,target);
      },LV_EVENT_CLICKED,this);ui_theme::dialog(box);return;
    }
    ingredientHandler_(ingredientContext_,IngredientAction::Save,item);return;
  }
  if(a == Action::SaveChannelName) {
    if(channelHandler_) channelHandler_(channelContext_,static_cast<int>(lv_dropdown_get_selected(careChannel_))+1,selectedIngredient(channelIngredient_));
    return;
  }
  if(a == Action::CalibratePrime || a == Action::PrimeArrived || a == Action::CarePrime ||
     a == Action::WashSolution || a == Action::WashWater) {
    if(cooking_) { showNotice("Сначала завершите или отмените приготовление"); return; }
    int pump = static_cast<int>(lv_dropdown_get_selected((a==Action::CalibratePrime || a==Action::PrimeArrived) ? primePump_ : careChannel_)) + 1;
    if(a == Action::CalibratePrime) { request({Action::Prime, pump, 0}); return; }
    if(a == Action::PrimeArrived) { request({Action::PrimeMeasured, pump, 0}); return; }
    float line = primeTimes_[pump - 1];
    if(line <= 0) { showNotice("Сначала откалибруйте трассу: Сервис / Трассы"); return; }
    if(a == Action::CarePrime) { request({Action::RunFor, pump, line}); return; }
    float passes = 0;
    if(!washPasses_.value(passes)) { showNotice("Число прогонов трассы: 1-10"); return; }
    float seconds = line * passes;
    if(seconds > 600) { showNotice("Промывка дольше 600 с. Уменьшите число прогонов"); return; }
    pending_ = {Action::RunFor, pump, seconds};
    char text[320];
    snprintf(text, sizeof(text), "%s\nОпустите входную трубку в %s, под выход поставьте пустую ёмкость.\n"
      "Насос проработает %.1f с (%.0f x %.1f с трассы).%s", pumpName(pump).c_str(),
      a == Action::WashSolution ? "моющий раствор" : "чистую воду", seconds, passes, line,
      a == Action::WashSolution ? "\nПосле раствора промойте канал чистой водой." : "");
    askConfirmation(a == Action::WashSolution ? "Промывка раствором" : "Промывка водой", text);
    return;
  }
  if(a == Action::NewRecipe || a == Action::EditRecipe) {
    if(cooking_) { showNotice("Сначала завершите или отмените приготовление"); return; }
    const Recipe *r = a == Action::EditRecipe ? selectedRecipe() : nullptr;
    if(a == Action::EditRecipe && !r) return;
    editingId_ = r ? r->id : 0;
    lv_dropdown_set_selected(firstPump_, r ? (r->firstPump - 1) * 2 + (r->reverseOrder ? 1 : 0) : 0);
    lv_dropdown_set_selected(recipeMode_, r && !r->layered ? 1 : 0);
    lv_textarea_set_text(recipeName_, r ? r->name.c_str() : "");
    char number[12];
    snprintf(number, sizeof(number), "%u", r ? r->ml1 : 50);
    lv_textarea_set_text(recipeMl1_.object(), number);
    snprintf(number, sizeof(number), "%u", r ? r->ml2 : 50);
    lv_textarea_set_text(recipeMl2_.object(), number);
    snprintf(number, sizeof(number), "%u", r ? r->ml3 : 0);
    lv_textarea_set_text(recipeMl3_.object(), number);
    for(unsigned i=0;i<3;++i) selectIngredient(recipeIngredient_[i],r ? r->ingredientIds[i] : 0);
    showPage(editor_); return;
  }
  if(a == Action::SaveRecipe) {
    if(cooking_ || !recipeHandler_) return;
    Recipe r; float ml1, ml2, ml3;
    r.id = editingId_; r.name = lv_textarea_get_text(recipeName_);
    auto first = r.name.find_first_not_of(' '), last = r.name.find_last_not_of(' ');
    r.name = first == std::string::npos ? "" : r.name.substr(first, last - first + 1);
    if(!recipeMl1_.value(ml1) || !recipeMl2_.value(ml2) || !recipeMl3_.value(ml3)) {
      showNotice("Объёмы должны быть от 0 до 1000 мл"); return;
    }
    r.ml1 = ml1; r.ml2 = ml2; r.ml3 = ml3;
    r.firstPump = lv_dropdown_get_selected(firstPump_) / 2 + 1;
    r.reverseOrder = lv_dropdown_get_selected(firstPump_) % 2 != 0;
    r.layered = lv_dropdown_get_selected(recipeMode_) == 0;
    for(unsigned i=0;i<3;++i) r.ingredientIds[i]=selectedIngredient(recipeIngredient_[i]);
    if(!validRecipe(r)) {
      showNotice("Введите название и ненулевой объём хотя бы одного компонента"); return;
    }
    recipeHandler_(recipeContext_, RecipeAction::Save, r); return;
  }
  if(a == Action::RemoveRecipe || a == Action::PrepareRecipe) {
    auto *r = selectedRecipe();
    if(!r || cooking_ || !recipeHandler_) return;
    if(a == Action::PrepareRecipe) {
      // The adapter knows the hardware state; it explains a refusal instead of a grey button.
      recipeRejected_ = false;
      recipeHandler_(recipeContext_, RecipeAction::Check, *r);
      if(recipeRejected_) return;
    }
    pendingRecipe_ = *r;
    pendingRecipeAction_ = a == Action::RemoveRecipe ? RecipeAction::Remove : RecipeAction::Prepare;
    auto *box = lv_msgbox_create(nullptr);
    lv_obj_set_style_text_font(box, &mixer_font_16, 0);
    lv_msgbox_add_title(box, a == Action::RemoveRecipe ? "Удалить рецепт?" : "Начать приготовление?");
    const std::string details=r->name+"\n"+recipeSummary(*r)+
      (a==Action::PrepareRecipe ? "\nПоставьте подходящую ёмкость." : "");
    lv_msgbox_add_text(box, details.c_str()); cancelButton(box);
    auto *ok = lv_msgbox_add_footer_button(box, "Подтвердить");
    lv_obj_set_style_text_font(ok, &mixer_font_16, 0); lv_obj_set_user_data(ok, box);
    lv_obj_add_event_cb(ok, recipeConfirmed, LV_EVENT_CLICKED, this);ui_theme::dialog(box); return;
  }
  float value = 0;
  bool valid = true;
  if(a == Action::Dose) valid = volume_[p-1].value(value);
  if(a == Action::Move) { valid = steps_.value(value); value *= p; }
  if(a == Action::SaveRate) valid = grams_.value(value);
  if(!valid) {
    showNotice(a == Action::Dose ? "Введите объём: 1-1000 мл" :
              a == Action::Move ? "Введите шаги: 1-1000" : "Введите массу: 0.01-999.99 г");
    return;
  }
  if(a == Action::Status) showTab(3);
  if(a == Action::Prime || a == Action::Measure || a == Action::CheckDose ||
     a == Action::SaveRate || a == Action::HeightStart) p = lv_dropdown_get_selected(pump_) + 1;
  pending_ = {a, p, value};
  if(a == Action::Home || a == Action::HeightStart || a == Action::HeightClear || a == Action::SaveRate || a == Action::StorageFormat) {
    auto *box = lv_msgbox_create(nullptr);
    lv_obj_set_style_text_font(box, &mixer_font_16, 0);
    lv_msgbox_add_title(box, "Подтверждение");
    lv_msgbox_add_text(box, a == Action::StorageFormat ? "Подготовить файловую память панели? Все рецепты, названия и время трасс на панели будут удалены. EEPROM Arduino не меняется." : a == Action::Home ? "Начать поиск верхнего концевика?" :
      a == Action::HeightStart ? "Стереть общую таблицу уровня, найти ноль и налить 5 мл выбранным насосом?" :
      a == Action::HeightClear ? "Стереть общую таблицу уровня из EEPROM?" : "Записать коэффициент насоса в EEPROM?");
    cancelButton(box);
    auto *ok = lv_msgbox_add_footer_button(box, "Выполнить");
    lv_obj_set_style_text_font(ok, &mixer_font_16, 0);
    lv_obj_set_user_data(ok, box);
    lv_obj_add_event_cb(ok, confirmed, LV_EVENT_CLICKED, this);
    ui_theme::dialog(box);return;
  }
  request(pending_);
}
void MixerUi::confirmed(lv_event_t *e) {
  auto *self = static_cast<MixerUi *>(lv_event_get_user_data(e));
  self->request(self->pending_);
  lv_msgbox_close(static_cast<lv_obj_t *>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
}
void MixerUi::request(const Command &c) {
  if(handler_) handler_(context_, c);
}
void MixerUi::setConnection(bool connected, bool working, const char *text) {
  (void)connected;
  working_ = working;
  lv_label_set_text(connection_, text);
  for(unsigned i = 0; i < controlCount_; ++i) {
    if(working_) lv_obj_remove_state(controls_[i], LV_STATE_DISABLED);
    else lv_obj_add_state(controls_[i], LV_STATE_DISABLED);
  }
}
void MixerUi::setStatus(const char *text) { lv_label_set_text(status_, text); }
void MixerUi::setLog(const char *text) {
  // Follow new lines only while the reader is at the end; keep position after scrolling up.
  lv_obj_update_layout(logBox_);
  bool atEnd = lv_obj_get_scroll_bottom(logBox_) <= 4;
  lv_label_set_text(log_, text);
  if(atEnd) { lv_obj_update_layout(logBox_); lv_obj_scroll_to_y(logBox_, 1000000, LV_ANIM_OFF); }

}
void MixerUi::setPort(const char *text) { if(port_) lv_textarea_set_text(port_, text); }
const char *MixerUi::port() const { return port_ ? lv_textarea_get_text(port_) : "UART"; }
void MixerUi::showTab(unsigned i) { showPage(tabs_); lv_tabview_set_active(tabs_, i, LV_ANIM_OFF); }

void MixerUi::showPage(lv_obj_t *page) {
  visiblePage_ = page;
  for(auto *p : {main_, catalog_, editor_, care_, tabs_, details_, ingredientsPage_,phonePage_}) {
    if(!p) continue;
    if(p == page) lv_obj_remove_flag(p, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
  }
  updateNavigation();
}
void MixerUi::updateNavigation() {
  if(!back_) return;
  auto visible = [](lv_obj_t *obj, bool show) {
    if(show) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  };
  visible(back_, visiblePage_ != main_);
  visible(statusButton_, visiblePage_ == tabs_);
  visible(stopButton_, cooking_ || calibrating_);
}
namespace {
lv_obj_t *findDialog(lv_obj_t *root) {
  if(lv_obj_check_type(root,&lv_msgbox_class)) return root;
  for(unsigned i=0;i<lv_obj_get_child_count(root);++i) if(auto *box=findDialog(lv_obj_get_child(root,i))) return box;
  return nullptr;
}
}
void MixerUi::dismissDialogs() { while(auto *box=findDialog(lv_layer_top())) lv_msgbox_close(box); }
void MixerUi::setMaintenanceRequired(bool required) {
  if(!required) {
    if(maintenance_) { lv_obj_delete(maintenance_); maintenance_=nullptr; }
    return;
  }
  if(!maintenance_) {
    dismissDialogs();
    maintenance_=lv_obj_create(lv_layer_top());
    lv_obj_set_pos(maintenance_,0,0); lv_obj_set_size(maintenance_,800,480);
    lv_obj_remove_flag(maintenance_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(maintenance_,0,0); lv_obj_set_style_border_width(maintenance_,0,0);
    lv_obj_set_style_radius(maintenance_,0,0);
    lv_obj_set_style_bg_color(maintenance_,lv_color_hex(0x101D32),0);
    lv_obj_set_style_text_font(maintenance_,&mixer_font_16,0);
    lv_obj_set_style_text_color(maintenance_,lv_color_hex(0xF5F7FC),0);
    auto shape=[&](int x,int y,int w,int h,uint32_t color,int radius) {
      auto *o=lv_obj_create(maintenance_); lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
      lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_style_border_width(o,0,0); lv_obj_set_style_radius(o,radius,0);
      lv_obj_set_style_bg_color(o,lv_color_hex(color),0); return o;
    };
    // Native LVGL illustration: a mixer head, drive rail and service wrench.
    shape(38,99,270,270,0x1B304C,135);
    shape(161,134,22,182,0x5480AA,11);
    shape(101,302,144,16,0x416486,8);
    shape(104,164,136,100,0xDCEAF5,26);
    shape(120,180,104,57,0x2A4765,15);
    shape(139,198,12,12,0xF6BD65,6); shape(195,198,12,12,0xF6BD65,6);
    shape(161,222,31,5,0xF6BD65,2);
    shape(222,239,14,81,0xF6BD65,7);
    shape(207,227,44,37,0xF6BD65,18);
    shape(218,222,22,20,0x1B304C,4);
    shape(222,302,14,14,0xB67F3B,7);
    auto *eyebrow=label(maintenance_,"SMART MIXER  /  СЕРВИС",345,119,420);
    lv_obj_set_style_text_color(eyebrow,lv_color_hex(0xF6BD65),0);
    auto *title=label(maintenance_,"Необходимо сервисное\nобслуживание",345,161,420);
    lv_obj_set_style_text_font(title,&mixer_font_title,0);
    label(maintenance_,"Не удалось найти верхнее положение штока.\nНасосы выключены, двигатель отключён.",345,247,420);
    auto *help=label(maintenance_,"Проверьте механизм и концевик.\nПосле устранения причины перезапустите Arduino.",345,318,420);
    lv_obj_set_style_text_color(help,lv_color_hex(0xA9BCD2),0);
    label(maintenance_,"Операции заблокированы",345,401,420);
  }
  lv_obj_move_foreground(maintenance_);
}
void MixerUi::setCalibrating(bool active) { calibrating_ = active; updateNavigation(); }
void MixerUi::showNotice(const char *message) {
  auto *box = lv_msgbox_create(nullptr);
  lv_obj_set_style_text_font(box, &mixer_font_16, 0);
  lv_msgbox_add_text(box, message); cancelButton(box, "Понятно");ui_theme::dialog(box);
}
void MixerUi::showMain() { showPage(main_); }
void MixerUi::createPhonePage(lv_obj_t *screen) {
  phonePage_=lv_obj_create(screen);lv_obj_set_pos(phonePage_,0,64);lv_obj_set_size(phonePage_,800,416);ui_theme::page(phonePage_);
  auto *wifiTitle=label(phonePage_,"Подключиться к Wi-Fi",88,24,288);
  auto *siteTitle=label(phonePage_,"Открыть редактор",424,24,288);
  for(auto *title:{wifiTitle,siteTitle}) lv_obj_set_style_text_align(title,LV_TEXT_ALIGN_CENTER,0);
#if LV_USE_QRCODE
  phoneQr_=lv_qrcode_create(phonePage_);phoneSiteQr_=lv_qrcode_create(phonePage_);
  for(auto *qr:{phoneQr_,phoneSiteQr_}) {
    lv_qrcode_set_size(qr,192);
    lv_qrcode_set_dark_color(qr,lv_color_hex(0x101827));lv_qrcode_set_light_color(qr,lv_color_hex(0xFFFFFF));
    // Keep a white quiet zone of at least four modules for phone cameras.
    lv_obj_set_style_border_width(qr,24,0);lv_obj_set_style_border_color(qr,lv_color_hex(0xFFFFFF),0);
  }
  lv_obj_set_pos(phoneQr_,112,72);lv_obj_set_pos(phoneSiteQr_,448,72);
  const char url[]="http://192.168.4.1";lv_qrcode_update(phoneSiteQr_,url,sizeof(url)-1);
#endif
  phoneOn_=button(phonePage_,"Включить Wi-Fi",285,350,230,Action::PhoneOn,0,false);ui_theme::button(phoneOn_);
  phoneOff_=button(phonePage_,"Выключить Wi-Fi",285,350,230,Action::PhoneOff,0,false);ui_theme::button(phoneOff_,ui_theme::purple);
  setPhoneState(false);
}
void MixerUi::setPhoneState(bool enabled,const char *ssid,const char *password) {
  if(!phonePage_) return;
  if(enabled) { lv_obj_add_flag(phoneOn_,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(phoneOff_,LV_OBJ_FLAG_HIDDEN); }
  else { lv_obj_remove_flag(phoneOn_,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(phoneOff_,LV_OBJ_FLAG_HIDDEN); }
  const bool ready=enabled&&ssid&&*ssid;
#if LV_USE_QRCODE
  if(ready) {
    const std::string data=std::string("WIFI:T:WPA;S:")+ssid+";P:"+password+";;";
    if(data!=phoneQrData_) { lv_qrcode_update(phoneQr_,data.data(),data.size());phoneQrData_=data; }
    lv_obj_remove_flag(phoneQr_,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(phoneSiteQr_,LV_OBJ_FLAG_HIDDEN);
  } else { lv_obj_add_flag(phoneQr_,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(phoneSiteQr_,LV_OBJ_FLAG_HIDDEN); }
#endif
}
void MixerUi::showRecipes() { showPage(catalog_); updateRecipeDetails(); }
void MixerUi::createRecipePages(lv_obj_t *screen) {
  auto page = [screen]() {
    auto *p = lv_obj_create(screen); lv_obj_set_pos(p, 0, 64); lv_obj_set_size(p, 800, 416);
    lv_obj_set_style_text_font(p, &mixer_font_16, 0); return p;
  };
  main_ = page(); catalog_ = page(); editor_ = page(); details_=page();
  for(auto *p:{catalog_,editor_,details_}) ui_theme::page(p);
  lv_obj_set_pos(main_, 0, 0); lv_obj_set_size(main_, 800, 480);
  lv_obj_set_style_pad_all(main_, 0, 0);
  lv_obj_set_style_border_width(main_, 0, 0);
  lv_obj_set_style_radius(main_, 0, 0);
  lv_obj_set_style_bg_color(main_, lv_color_hex(0x101827), 0);
  lv_obj_remove_flag(main_, LV_OBJ_FLAG_SCROLLABLE);
  auto *brand = label(main_, "Smart Mixer", 24, 20, 300);
  lv_obj_set_style_text_font(brand, &mixer_font_title, 0);
  lv_obj_set_style_text_color(brand, lv_color_hex(0xFFFFFF), 0);
#ifdef SMART_MIXER_PANEL_UI
  auto *phone=button(main_,"Подключить телефон",554,16,230,Action::PhoneOpen,0,false);
  lv_obj_set_height(phone,36);ui_theme::button(phone,ui_theme::surface);
#else
  auto *hint = label(main_, "Выберите действие", 476, 26, 300);
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_style_text_color(hint, lv_color_hex(0x8FA3BF), 0);
#endif
  // One large primary card on the left, three secondary cards on the right.
  // Illustrations are generated by scripts/make_menu_images.py (menu_images.c).
  struct Card { const char *title, *subtitle; Action action; uint32_t top, bottom; const lv_image_dsc_t *image; };
  const Card cards[] = {
    {"Приготовить\nнапиток", "Выбрать рецепт и налить", Action::Recipes, 0x1A4A52, 0x10303A, &menu_cocktail},
    {"Добавить рецепт", "Ингредиенты, объёмы и порядок налива", Action::NewRecipe, 0x3C3150, 0x281F36, &menu_recipe},
    {"Прокачка и промывка", "Выбрать жидкости и подготовить каналы", Action::Care, 0x274536, 0x182C22, &menu_care},
    {"Сервисный режим", "Дозирование, привод, калибровка, связь", Action::Service, 0x2A3F5C, 0x1A283C, &menu_service},
  };
  for(unsigned i = 0; i < 4; ++i) {
    const bool primary = i == 0;
    auto *card = primary ? button(main_, cards[i].title, 16, 68, 312, cards[i].action, 0, false)
                         : button(main_, cards[i].title, 340, 68 + (i - 1) * 134, 444, cards[i].action, 0, false);
    lv_obj_set_height(card, primary ? 396 : 124);
    lv_obj_set_style_radius(card, 20, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    // Solid fills: gradients band visibly at the panel's 16-bit colour depth.
    lv_obj_set_style_bg_color(card, lv_color_hex(cards[i].top), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(card, LV_OPA_10, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(cards[i].bottom), LV_STATE_PRESSED);
    // Child 0 stays the title label: tests and adapters find menu buttons by it.
    auto *caption = lv_obj_get_child(card, 0);
    lv_obj_set_style_text_font(caption, &mixer_font_title, 0);
    lv_obj_set_style_text_color(caption, lv_color_hex(0xFFFFFF), 0);
    auto *subtitle = lv_label_create(card);
    lv_label_set_text(subtitle, cards[i].subtitle);
    lv_obj_set_style_text_color(subtitle, lv_color_hex(0xD6E0EA), 0);
    lv_obj_set_style_text_opa(subtitle, LV_OPA_80, 0);
    auto *image = lv_image_create(card);
    lv_image_set_src(image, cards[i].image);
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    if(primary) {
      lv_obj_align(image, LV_ALIGN_TOP_MID, 0, 52);
      lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, -64);
      lv_obj_set_style_text_align(subtitle, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(subtitle, LV_ALIGN_BOTTOM_MID, 0, -28);
    } else {
      lv_obj_align(image, LV_ALIGN_LEFT_MID, 16, 0);
      lv_obj_align(caption, LV_ALIGN_TOP_LEFT, 118, 26);
      lv_obj_set_width(subtitle, 314);
      lv_obj_align(subtitle, LV_ALIGN_TOP_LEFT, 118, 64);
    }
  }
  auto *heading=label(catalog_,"Напитки",24,8,740);lv_obj_set_style_text_font(heading,&mixer_font_title,0);
  recipeCards_=lv_obj_create(catalog_);lv_obj_set_pos(recipeCards_,16,54);lv_obj_set_size(recipeCards_,768,326);
  ui_theme::page(recipeCards_);lv_obj_add_flag(recipeCards_,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(recipeCards_,LV_DIR_HOR);lv_obj_set_scroll_snap_x(recipeCards_,LV_SCROLL_SNAP_START);
  lv_obj_add_flag(recipeCards_,LV_OBJ_FLAG_SCROLL_ONE);lv_obj_set_scrollbar_mode(recipeCards_,LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(recipeCards_,[](lv_event_t *e){static_cast<MixerUi *>(lv_event_get_user_data(e))->updateRecipePage();},LV_EVENT_SCROLL_END,this);
  recipePages_=lv_obj_create(catalog_);lv_obj_set_pos(recipePages_,16,396);lv_obj_set_size(recipePages_,768,12);ui_theme::page(recipePages_);
  auto *nameTitle=label(editor_,"Название рецепта",24,8,500);lv_obj_set_style_text_color(nameTitle,lv_color_hex(ui_theme::muted),0);
  auto *manage=button(editor_,"Ингредиенты",580,0,196,Action::Ingredients,0,false);lv_obj_set_height(manage,32);
  recipeName_=lv_textarea_create(editor_);lv_obj_set_pos(recipeName_,24,40);lv_obj_set_size(recipeName_,752,48);
  lv_textarea_set_one_line(recipeName_,true);lv_textarea_set_max_length(recipeName_,32);
  for(unsigned i=0;i<3;++i) {
    const int x=24+i*256;char title[40];snprintf(title,sizeof(title),"Компонент %u",i+1);
    editorPumpLabels_[i]=label(editor_,title,x,102,230);
    recipeIngredient_[i]=lv_dropdown_create(editor_);lv_obj_set_pos(recipeIngredient_[i],x,128);lv_obj_set_size(recipeIngredient_[i],224,44);
    lv_obj_set_style_text_font(lv_dropdown_get_list(recipeIngredient_[i]),&mixer_font_16,0);
  }
  recipeMl1_.create(editor_,24,184,0,1000,50);recipeMl2_.create(editor_,280,184,0,1000,50);recipeMl3_.create(editor_,536,184,0,1000,0);
  label(editor_,"Порядок компонентов",24,258,245);
  firstPump_=lv_dropdown_create(editor_);lv_obj_set_pos(firstPump_,280,246);lv_obj_set_size(firstPump_,496,44);
  lv_dropdown_set_options(firstPump_,"1 / 2 / 3\n1 / 3 / 2\n2 / 1 / 3\n2 / 3 / 1\n3 / 1 / 2\n3 / 2 / 1");
  label(editor_,"Режим",24,310,230);
  recipeMode_=lv_dropdown_create(editor_);lv_obj_set_pos(recipeMode_,280,298);lv_obj_set_size(recipeMode_,496,44);
  lv_dropdown_set_options(recipeMode_,"Слоями\nСмешать у края");
  for(auto *o:{firstPump_,recipeMode_}) lv_obj_set_style_text_font(lv_dropdown_get_list(o),&mixer_font_16,0);
  button(editor_,"Сохранить рецепт",24,354,752,Action::SaveRecipe,0,false);
  auto *detailCard=lv_obj_create(details_);lv_obj_set_pos(detailCard,24,24);lv_obj_set_size(detailCard,752,240);
  lv_obj_remove_flag(detailCard,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_radius(detailCard,20,0);
  lv_obj_set_style_bg_color(detailCard,lv_color_hex(ui_theme::teal),0);lv_obj_set_style_border_width(detailCard,0,0);
  lv_obj_set_style_pad_all(detailCard,20,0);
  detailTitle_=label(detailCard,"",0,0,708);lv_obj_set_style_text_font(detailTitle_,&mixer_font_title,0);
  recipeDetails_=label(detailCard,"",0,52,708);lv_obj_set_height(recipeDetails_,140);lv_obj_set_style_text_line_space(recipeDetails_,6,0);
  recipeMessage_=label(details_,"",24,278,752);
  progress_=lv_bar_create(details_);lv_obj_set_pos(progress_,24,310);lv_obj_set_size(progress_,752,10);
  lv_obj_set_style_bg_color(progress_,lv_color_hex(ui_theme::surface),0);
  lv_obj_set_style_bg_color(progress_,lv_color_hex(0x78B7BC),LV_PART_INDICATOR);
  recipeButtons_[0]=button(details_,"Приготовить",24,336,360,Action::PrepareRecipe,0,false);
  recipeButtons_[1]=button(details_,"Изменить",400,336,180,Action::EditRecipe,0,false);
  recipeButtons_[2]=button(details_,"Удалить",596,336,180,Action::RemoveRecipe,0,false);
  ui_theme::tree(editor_);ui_theme::tree(details_);
  setRecipes({});
}
std::string MixerUi::ingredientName(uint32_t id) const {
  for(const auto &item:ingredients_) if(item.id==id) return item.name;
  return "Не выбран";
}
uint32_t MixerUi::selectedIngredient(lv_obj_t *dropdown) const {
  if(!dropdown) return 0;
  unsigned selected=lv_dropdown_get_selected(dropdown);
  return selected && selected<=ingredients_.size() ? ingredients_[selected-1].id : 0;
}
void MixerUi::selectIngredient(lv_obj_t *dropdown,uint32_t id) {
  unsigned selected=0;for(unsigned i=0;i<ingredients_.size();++i) if(ingredients_[i].id==id) selected=i+1;
  lv_dropdown_set_selected(dropdown,selected);
}
std::string MixerUi::recipeSummary(const Recipe &r) const {
  const uint16_t ml[]={r.ml1,r.ml2,r.ml3};
  const unsigned orders[6][3]={{1,2,3},{1,3,2},{2,1,3},{2,3,1},{3,1,2},{3,2,1}};
  std::string text;char amount[32];
  for(unsigned slot:orders[(r.firstPump-1)*2+(r.reverseOrder?1:0)]) if(ml[slot-1]) {
    snprintf(amount,sizeof(amount)," — %u мл\n",ml[slot-1]);text+=ingredientName(r.ingredientIds[slot-1])+amount;
  }
  snprintf(amount,sizeof(amount),"Всего %u мл",r.ml1+r.ml2+r.ml3);
  return text+amount+"  /  "+(r.layered ? "Слоями" : "Смешать у края");
}
void MixerUi::setRecipes(const std::vector<Recipe> &r) {
  recipes_=r;
  if(!selectedRecipe() && !recipes_.empty()) selectedRecipeId_=recipes_.front().id;
  refreshRecipeCards();updateRecipeDetails();
}
void MixerUi::refreshRecipeCards() {
  const int offset=lv_obj_get_scroll_x(recipeCards_);
  const int previous=offset>0 ? ((offset+384)/768)*768 : 0;
  lv_obj_clean(recipeCards_);lv_obj_clean(recipePages_);
  if(recipes_.empty()) {
    auto *hint=label(recipeCards_,"Пока нет рецептов. Добавьте первый с главного экрана.",8,72,740);
    lv_obj_set_style_text_color(hint,lv_color_hex(ui_theme::muted),0);
    lv_obj_scroll_to_x(recipeCards_,0,LV_ANIM_OFF);return;
  }
  const unsigned pageCount=(recipes_.size()+2)/3;
  for(unsigned p=0;p<pageCount;++p) {
    auto *page=lv_obj_create(recipeCards_);lv_obj_set_pos(page,p*768,0);lv_obj_set_size(page,768,326);ui_theme::page(page);
    lv_obj_add_flag(page,LV_OBJ_FLAG_SNAPPABLE);
    if(pageCount>1) {
      auto *dot=lv_obj_create(recipePages_);lv_obj_set_pos(dot,(768-static_cast<int>(pageCount)*16)/2+p*16,2);lv_obj_set_size(dot,8,8);
      lv_obj_remove_flag(dot,LV_OBJ_FLAG_SCROLLABLE);lv_obj_remove_flag(dot,LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_style_radius(dot,4,0);lv_obj_set_style_border_width(dot,0,0);
    }
  }
  for(unsigned i=0;i<recipes_.size();++i) {
    auto *card=lv_button_create(lv_obj_get_child(recipeCards_,i/3));lv_obj_set_pos(card,(i%3)*256,0);lv_obj_set_size(card,248,314);
    ui_theme::button(card,ui_theme::teal);lv_obj_set_style_radius(card,20,0);
    lv_obj_set_user_data(card,reinterpret_cast<void *>(static_cast<uintptr_t>(recipes_[i].id)));
    auto *title=label(card,recipes_[i].name.c_str(),0,0,220);lv_obj_set_style_text_font(title,&mixer_font_title,0);
    lv_obj_set_size(title,220,64);lv_label_set_long_mode(title,LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title,LV_TEXT_ALIGN_CENTER,0);lv_obj_align(title,LV_ALIGN_BOTTOM_MID,0,-2);
    lv_obj_add_event_cb(card,[](lv_event_t *e){
      auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));auto *card=lv_event_get_target_obj(e);
      const auto id=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(card)));
      for(const auto &recipe:self->recipes_) if(recipe.id==id) { lv_area_t area;lv_obj_get_coords(card,&area);drawGlass(lv_event_get_layer(e),area,recipeGlass(recipe,self->ingredients_));break; }
    },LV_EVENT_DRAW_MAIN,this);
    lv_obj_add_event_cb(card,[](lv_event_t *e){
      auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));if(self->cooking_) return;
      self->selectedRecipeId_=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
      self->updateRecipeDetails();self->showPage(self->details_);
    },LV_EVENT_CLICKED,this);
  }
  lv_obj_update_layout(recipeCards_);
  const int last=(pageCount-1)*768;
  lv_obj_scroll_to_x(recipeCards_,previous>last ? last : previous,LV_ANIM_OFF);
  updateRecipePage();
}
void MixerUi::updateRecipePage() {
  const unsigned page=static_cast<unsigned>((lv_obj_get_scroll_x(recipeCards_)+384)/768);
  for(unsigned i=0;i<lv_obj_get_child_count(recipePages_);++i)
    lv_obj_set_style_bg_color(lv_obj_get_child(recipePages_,i),lv_color_hex(i==page ? 0x78B7BC : 0x34475E),0);
}
const Recipe *MixerUi::selectedRecipe() const {
  for(const auto &r:recipes_) if(r.id==selectedRecipeId_) return &r;
  return nullptr;
}
void MixerUi::updateRecipeDetails() {
  const auto *r=selectedRecipe();
  lv_label_set_text(detailTitle_,r ? r->name.c_str() : "");
  lv_label_set_text(recipeDetails_,r ? recipeSummary(*r).c_str() : "");
  for(auto *b:recipeButtons_) {
    if(r && !cooking_) lv_obj_remove_state(b,LV_STATE_DISABLED);else lv_obj_add_state(b,LV_STATE_DISABLED);
  }
}
void MixerUi::recipeConfirmed(lv_event_t *e) {
  auto *self = static_cast<MixerUi *>(lv_event_get_user_data(e));
  if(!self->cooking_ && self->recipeHandler_) self->recipeHandler_(self->recipeContext_, self->pendingRecipeAction_, self->pendingRecipe_);
  lv_msgbox_close(static_cast<lv_obj_t *>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
}
void MixerUi::rejectRecipe(const char *reason) {
  recipeRejected_ = true;
  auto *box = lv_msgbox_create(nullptr);
  lv_obj_set_style_text_font(box, &mixer_font_16, 0);
  lv_obj_set_width(box, 520);
  lv_msgbox_add_title(box, "Сейчас приготовить нельзя");
  lv_msgbox_add_text(box, reason);
  cancelButton(box, "Понятно");ui_theme::dialog(box);

}
void MixerUi::setRecipeHandler(RecipeHandler h, void *context) { recipeHandler_ = h; recipeContext_ = context; }
void MixerUi::setRecipeMessage(const char *message) { if(message && *message) showNotice(message); }
void MixerUi::setCooking(bool ready, bool busy, const char *message, int percent) {
  recipeReady_ = ready; cooking_ = busy;
  lv_label_set_text(recipeMessage_,busy ? message : "");
  if(busy) lv_obj_remove_flag(progress_,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(progress_,LV_OBJ_FLAG_HIDDEN);
  lv_bar_set_value(progress_,percent,LV_ANIM_OFF);
  updateRecipeDetails();
  updateNavigation();
}

void MixerUi::askConfirmation(const char *title, const char *text) {
  auto *box = lv_msgbox_create(nullptr);
  lv_obj_set_style_text_font(box, &mixer_font_16, 0);
  lv_msgbox_add_title(box, title);
  lv_msgbox_add_text(box, text);
  cancelButton(box);
  auto *ok = lv_msgbox_add_footer_button(box, "Выполнить");
  lv_obj_set_style_text_font(ok, &mixer_font_16, 0);
  lv_obj_set_user_data(ok, box);
  lv_obj_add_event_cb(ok, confirmed, LV_EVENT_CLICKED, this);ui_theme::dialog(box);
}
std::string MixerUi::pumpName(int pump) const {
  std::string name = "Насос " + std::to_string(pump);
  const std::string &ingredient = channels_[pump - 1];
  return ingredient.empty() ? name : name + " — " + ingredient;
}
void MixerUi::createCarePage(lv_obj_t *screen) {
  care_=lv_obj_create(screen);lv_obj_set_pos(care_,0,64);lv_obj_set_size(care_,800,416);ui_theme::page(care_);
  auto *heading=label(care_,"Каналы и промывка",24,12,500);lv_obj_set_style_text_font(heading,&mixer_font_title,0);
  auto *manage=button(care_,"Ингредиенты",580,0,196,Action::Ingredients,0,false);lv_obj_set_height(manage,44);
  careChannel_=lv_dropdown_create(care_);lv_obj_set_pos(careChannel_,24,74);lv_obj_set_size(careChannel_,232,48);
  lv_obj_add_event_cb(careChannel_,careChannelChanged,LV_EVENT_VALUE_CHANGED,this);
  channelIngredient_=lv_dropdown_create(care_);lv_obj_set_pos(channelIngredient_,272,74);lv_obj_set_size(channelIngredient_,292,48);
  button(care_,"Назначить",580,74,196,Action::SaveChannelName,0,false);
  auto *prime=button(care_,"Прокачать",24,154,752,Action::CarePrime);lv_obj_set_height(prime,60);
  label(care_,"Промывка: раствор, затем чистая вода. Прогонов трассы:",24,246,752);
  washPasses_.create(care_,24,284,1,10,2);
  button(care_,"Раствором",280,284,232,Action::WashSolution);
  button(care_,"Водой",536,284,240,Action::WashWater);
  for(auto *o:{careChannel_,channelIngredient_}) lv_obj_set_style_text_font(lv_dropdown_get_list(o),&mixer_font_16,0);
  ui_theme::tree(care_);
}
void MixerUi::careChannelChanged(lv_event_t *e) {
  auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));
  self->selectIngredient(self->channelIngredient_,self->assigned_[lv_dropdown_get_selected(self->careChannel_)]);
}
void MixerUi::updatePrimeInfo() {
  if(!primeInfo_ || !primePump_) return;
  float line=primeTimes_[lv_dropdown_get_selected(primePump_)];char text[80];
  if(line>0) snprintf(text,sizeof(text),"Время заполнения трассы: %.2f с",line);
  else snprintf(text,sizeof(text),"Время заполнения трассы ещё не измерено");
  lv_label_set_text(primeInfo_,text);
}
void MixerUi::setPrimeTimes(float pump1,float pump2,float pump3) {
  primeTimes_[0]=pump1;primeTimes_[1]=pump2;primeTimes_[2]=pump3;updatePrimeInfo();
}
void MixerUi::refreshChannels() {
  for(unsigned p=0;p<3;++p) lv_label_set_text(pumpTitles_[p],pumpName(p+1).c_str());
  if(careChannel_) {
    unsigned selected=lv_dropdown_get_selected(careChannel_);
    std::string options=pumpName(1)+"\n"+pumpName(2)+"\n"+pumpName(3);
    lv_dropdown_set_options(careChannel_,options.c_str());lv_dropdown_set_selected(careChannel_,selected);
    selectIngredient(channelIngredient_,assigned_[selected]);
  }
}
void MixerUi::setChannelNames(const std::string &pump1,const std::string &pump2,const std::string &pump3) {
  channels_[0]=pump1;channels_[1]=pump2;channels_[2]=pump3;refreshChannels();
}
void MixerUi::setIngredients(const std::vector<Ingredient> &items,const uint32_t assigned[3]) {
  uint32_t selected[3]={};for(unsigned i=0;i<3;++i) selected[i]=selectedIngredient(recipeIngredient_[i]);
  ingredients_=items;for(unsigned i=0;i<3;++i) assigned_[i]=assigned[i];
  std::string options="Не выбран";for(const auto &item:ingredients_) options+="\n"+item.name;
  for(unsigned i=0;i<3;++i) { lv_dropdown_set_options(recipeIngredient_[i],options.c_str());selectIngredient(recipeIngredient_[i],selected[i]); }
  lv_dropdown_set_options(channelIngredient_,options.c_str());selectIngredient(channelIngredient_,assigned_[lv_dropdown_get_selected(careChannel_)]);
  refreshIngredientList();refreshRecipeCards();updateRecipeDetails();
}
void MixerUi::createIngredientsPage(lv_obj_t *screen) {
  ingredientsPage_=lv_obj_create(screen);lv_obj_set_pos(ingredientsPage_,0,64);lv_obj_set_size(ingredientsPage_,800,416);ui_theme::page(ingredientsPage_);
  auto *heading=label(ingredientsPage_,"Ингредиенты",24,8,740);lv_obj_set_style_text_font(heading,&mixer_font_title,0);
  ingredientList_=lv_obj_create(ingredientsPage_);lv_obj_set_pos(ingredientList_,24,54);lv_obj_set_size(ingredientList_,344,340);
  ui_theme::page(ingredientList_);lv_obj_add_flag(ingredientList_,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_scroll_dir(ingredientList_,LV_DIR_VER);
  label(ingredientsPage_,"Название",400,60,360);
  ingredientName_=lv_textarea_create(ingredientsPage_);lv_obj_set_pos(ingredientName_,400,90);lv_obj_set_size(ingredientName_,376,56);
  lv_textarea_set_one_line(ingredientName_,true);lv_textarea_set_max_length(ingredientName_,24);
  label(ingredientsPage_,"Цвет",400,154,200);
  ingredientColorPreview_=lv_obj_create(ingredientsPage_);lv_obj_set_pos(ingredientColorPreview_,720,154);lv_obj_set_size(ingredientColorPreview_,56,16);
  lv_obj_set_style_border_width(ingredientColorPreview_,0,0);lv_obj_set_style_radius(ingredientColorPreview_,8,0);
  lv_obj_remove_flag(ingredientColorPreview_,LV_OBJ_FLAG_SCROLLABLE);
  for(unsigned i=0;i<12;++i) {
    auto *swatch=lv_button_create(ingredientsPage_);ingredientSwatches_[i]=swatch;
    lv_obj_set_pos(swatch,400+(i%6)*64,184+(i/6)*46);lv_obj_set_size(swatch,52,36);
    lv_obj_set_user_data(swatch,reinterpret_cast<void *>(static_cast<uintptr_t>(ingredientColors[i])));
    lv_obj_add_event_cb(swatch,[](lv_event_t *e){auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));self->ingredientColor_=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));self->updateIngredientColor();},LV_EVENT_CLICKED,this);
  }
  ingredientSave_=button(ingredientsPage_,"Добавить",400,284,376,Action::SaveIngredient,0,false);
  ingredientDelete_=button(ingredientsPage_,"Удалить",400,346,180,Action::RemoveIngredient,0,false);
  ingredientCancel_=button(ingredientsPage_,"Отмена",596,346,180,Action::CancelIngredientEdit,0,false);
  ui_theme::tree(ingredientsPage_);updateIngredientColor();updateIngredientEdit();
}
void MixerUi::refreshIngredientList() {
  lv_obj_clean(ingredientList_);
  for(unsigned i=0;i<ingredients_.size();++i) {
    auto *row=lv_button_create(ingredientList_);lv_obj_set_pos(row,0,i*60);lv_obj_set_size(row,328,52);ui_theme::button(row,ui_theme::purple);
    lv_obj_set_user_data(row,reinterpret_cast<void *>(static_cast<uintptr_t>(ingredients_[i].id)));
    auto *text=label(row,ingredients_[i].name.c_str(),24,0,272);lv_label_set_long_mode(text,LV_LABEL_LONG_DOT);lv_obj_align(text,LV_ALIGN_LEFT_MID,24,0);
    auto *dot=lv_obj_create(row);lv_obj_set_size(dot,16,16);lv_obj_align(dot,LV_ALIGN_LEFT_MID,0,0);
    lv_obj_remove_flag(dot,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(dot,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(dot,0,0);lv_obj_set_style_radius(dot,8,0);lv_obj_set_style_bg_color(dot,lv_color_hex(ingredients_[i].color),0);
    lv_obj_add_event_cb(row,[](lv_event_t *e){auto *self=static_cast<MixerUi *>(lv_event_get_user_data(e));
      self->editingIngredientId_=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
      for(const auto &item:self->ingredients_) if(item.id==self->editingIngredientId_) self->ingredientColor_=item.color;
      lv_textarea_set_text(self->ingredientName_,self->ingredientName(self->editingIngredientId_).c_str());self->updateIngredientColor();self->updateIngredientEdit();
    },LV_EVENT_CLICKED,this);
  }
}
void MixerUi::updateIngredientEdit() {
  lv_label_set_text(lv_obj_get_child(ingredientSave_,0),editingIngredientId_ ? "Сохранить изменения" : "Добавить");
  for(auto *o:{ingredientCancel_,ingredientDelete_}) {
    if(editingIngredientId_) lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
  }
}
void MixerUi::updateIngredientColor() {
  if(ingredientColorPreview_) lv_obj_set_style_bg_color(ingredientColorPreview_,lv_color_hex(ingredientColor_),0);
  for(unsigned i=0;i<12;++i) if(ingredientSwatches_[i]) {
    auto *o=ingredientSwatches_[i];lv_obj_set_style_bg_color(o,lv_color_hex(ingredientColors[i]),0);
    lv_obj_set_style_bg_color(o,lv_color_hex(ingredientColors[i]),LV_STATE_PRESSED);
    lv_obj_set_style_border_width(o,ingredientColor_==ingredientColors[i] ? 3 : 1,0);
    lv_obj_set_style_border_color(o,lv_color_hex(ingredientColor_==ingredientColors[i] ? 0xFFFFFF : 0x496078),0);
  }
}
void MixerUi::ingredientSaved() { editingIngredientId_=0;ingredientColor_=0xF4C95D;lv_textarea_set_text(ingredientName_,"");updateIngredientColor();updateIngredientEdit(); }
void MixerUi::showIngredients() { if(!cooking_) { ingredientSaved();showPage(ingredientsPage_); } }
void MixerUi::setChannelHandler(ChannelHandler h, void *context) { channelHandler_ = h; channelContext_ = context; }
void MixerUi::setChannelMessage(const char *message) { if(message && *message) showNotice(message); }
void MixerUi::showCare() { dispatch(Action::Care, 0); }
void MixerUi::setEepromInfo(const char *text) { if(eepromInfo_) lv_label_set_text(eepromInfo_, text); }
void MixerUi::showHeightTable(const char *rows) {
  auto *box = lv_msgbox_create(nullptr);
  lv_obj_set_style_text_font(box, &mixer_font_16, 0);
  lv_obj_set_width(box, 440);
  lv_msgbox_add_title(box, "Таблица уровня");
  lv_msgbox_add_text(box, rows);
  auto *content = lv_msgbox_get_content(box);
  lv_obj_set_style_max_height(content, 280, 0);
  lv_obj_set_scroll_dir(content, LV_DIR_VER);
  cancelButton(box, "Понятно");ui_theme::dialog(box);
}
}
