#include "TouchKeyboard.h"
#include "UiTheme.h"
#include <string.h>
#include <string>
LV_FONT_DECLARE(mixer_font_16);
namespace smart_mixer {
namespace {
const char *const russian[]={"й","ц","у","к","е","н","г","ш","щ","з","х","ъ","\n",
 "ф","ы","в","а","п","р","о","л","д","ж","э","\n",
 "я","ч","с","м","и","т","ь","б","ю",".",LV_SYMBOL_BACKSPACE,"\n"," ",LV_SYMBOL_OK,""};
const char *const russianUpper[]={"Й","Ц","У","К","Е","Н","Г","Ш","Щ","З","Х","Ъ","\n",
 "Ф","Ы","В","А","П","Р","О","Л","Д","Ж","Э","\n",
 "Я","Ч","С","М","И","Т","Ь","Б","Ю",".",LV_SYMBOL_BACKSPACE,"\n"," ",LV_SYMBOL_OK,""};
constexpr auto key=static_cast<lv_buttonmatrix_ctrl_t>(1);
const lv_buttonmatrix_ctrl_t controls[]={key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,key,static_cast<lv_buttonmatrix_ctrl_t>(6),static_cast<lv_buttonmatrix_ctrl_t>(2)};
}
void TouchKeyboard::attach(lv_obj_t *root,void (*stop)(void *),void *context) {
  font_=mixer_font_16; font_.fallback=&lv_font_montserrat_20;
  stopCallback_=stop; context_=context; scan(root);
}
void TouchKeyboard::scan(lv_obj_t *root) {
  if(lv_obj_check_type(root,&lv_textarea_class)) {
    lv_obj_add_event_cb(root,[](lv_event_t *event) {
      static_cast<TouchKeyboard *>(lv_event_get_user_data(event))->open(lv_event_get_target_obj(event));
    },LV_EVENT_CLICKED,this);
  }
  const unsigned count=lv_obj_get_child_count(root);
  for(unsigned i=0;i<count;++i) scan(lv_obj_get_child(root,i));
}
void TouchKeyboard::setBusy(bool value) {
  busy_=value;
  if(stop_) { if(value) lv_obj_remove_flag(stop_,LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(stop_,LV_OBJ_FLAG_HIDDEN); }
}
void TouchKeyboard::open(lv_obj_t *field) {
  if(overlay_) return;
  original_=field;
  overlay_=lv_obj_create(lv_layer_top()); lv_obj_set_size(overlay_,800,480); lv_obj_set_pos(overlay_,0,0);
  ui_theme::page(overlay_);lv_obj_set_style_text_font(overlay_,&font_,0);
  lv_obj_set_style_pad_all(overlay_,8,0); lv_obj_remove_flag(overlay_,LV_OBJ_FLAG_SCROLLABLE);
  auto button=[this](const char *name,int x) {
    auto *b=lv_button_create(overlay_); lv_obj_set_pos(b,x,0); lv_obj_set_size(b,160,44);
    ui_theme::button(b);auto *label=lv_label_create(b); lv_label_set_text(label,name); lv_obj_center(label); return b;
  };
  auto *done=button("Готово",0); auto *cancel=button("Отмена",170); auto *language=button("РУС / ENG",340); auto *shift=button("Аа",510); lv_obj_set_width(shift,90);
  stop_=button("Стоп",610); lv_obj_set_style_bg_color(stop_,lv_color_hex(0xBA384B),0); setBusy(busy_);
  lv_obj_add_event_cb(done,[](lv_event_t *e){ static_cast<TouchKeyboard *>(lv_event_get_user_data(e))->close(true); },LV_EVENT_CLICKED,this);
  lv_obj_add_event_cb(cancel,[](lv_event_t *e){ static_cast<TouchKeyboard *>(lv_event_get_user_data(e))->close(false); },LV_EVENT_CLICKED,this);
  lv_obj_add_event_cb(stop_,[](lv_event_t *e){ auto *self=static_cast<TouchKeyboard *>(lv_event_get_user_data(e)); if(self->stopCallback_) self->stopCallback_(self->context_); },LV_EVENT_CLICKED,this);
  edit_=lv_textarea_create(overlay_); lv_obj_set_pos(edit_,0,64); lv_obj_set_size(edit_,770,65); lv_textarea_set_one_line(edit_,true);
  lv_textarea_set_max_length(edit_,lv_textarea_get_max_length(field));
  const char *accepted=lv_textarea_get_accepted_chars(field);
  lv_textarea_set_accepted_chars(edit_,accepted); lv_textarea_set_text(edit_,lv_textarea_get_text(field));
  ui_theme::field(edit_);
  keyboard_=lv_keyboard_create(overlay_); lv_obj_set_align(keyboard_,LV_ALIGN_TOP_LEFT); lv_obj_set_pos(keyboard_,0,148); lv_obj_set_size(keyboard_,770,305);
  lv_obj_set_style_text_font(keyboard_,&font_,LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keyboard_,lv_color_hex(ui_theme::background),0);
  lv_obj_set_style_bg_color(keyboard_,lv_color_hex(ui_theme::surface),LV_PART_ITEMS);
  lv_obj_set_style_text_color(keyboard_,lv_color_hex(ui_theme::text),LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keyboard_,lv_color_hex(ui_theme::teal),static_cast<lv_style_selector_t>(LV_PART_ITEMS)|static_cast<lv_style_selector_t>(LV_STATE_PRESSED));
  lv_obj_set_style_radius(keyboard_,10,LV_PART_ITEMS);
  lv_keyboard_set_map(keyboard_,LV_KEYBOARD_MODE_USER_1,russian,controls);
  lv_keyboard_set_map(keyboard_,LV_KEYBOARD_MODE_USER_2,russianUpper,controls);
  lv_keyboard_set_textarea(keyboard_,edit_);
  if(accepted) { lv_keyboard_set_mode(keyboard_,LV_KEYBOARD_MODE_NUMBER); lv_obj_add_flag(language,LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(shift,LV_OBJ_FLAG_HIDDEN); }
  else lv_keyboard_set_mode(keyboard_,russian_ ? (upper_ ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1) : (upper_ ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_TEXT_LOWER));
  lv_obj_add_event_cb(language,[](lv_event_t *e){ auto *self=static_cast<TouchKeyboard *>(lv_event_get_user_data(e)); self->russian_=!self->russian_; lv_keyboard_set_mode(self->keyboard_,self->russian_ ? (self->upper_ ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1) : (self->upper_ ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_TEXT_LOWER)); },LV_EVENT_CLICKED,this);
  lv_obj_add_event_cb(shift,[](lv_event_t *e){ auto *self=static_cast<TouchKeyboard *>(lv_event_get_user_data(e)); self->upper_=!self->upper_; lv_keyboard_set_mode(self->keyboard_,self->russian_ ? (self->upper_ ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1) : (self->upper_ ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_TEXT_LOWER)); },LV_EVENT_CLICKED,this);
  lv_obj_add_event_cb(keyboard_,[](lv_event_t *e){ auto *self=static_cast<TouchKeyboard *>(lv_event_get_user_data(e)); self->close(lv_event_get_code(e)==LV_EVENT_READY); },LV_EVENT_READY,this);
  lv_obj_add_event_cb(keyboard_,[](lv_event_t *e){ static_cast<TouchKeyboard *>(lv_event_get_user_data(e))->close(false); },LV_EVENT_CANCEL,this);
}
void TouchKeyboard::close(bool commit) {
  if(!overlay_) return;
  if(commit && lv_obj_is_valid(original_)) {
    std::string text=lv_textarea_get_text(edit_);
    if(lv_textarea_get_accepted_chars(original_)) for(char &c:text) if(c==',') c='.';
    lv_textarea_set_text(original_,""); lv_textarea_add_text(original_,text.c_str());
  }
  auto *old=overlay_; overlay_=original_=edit_=keyboard_=stop_=nullptr;
  lv_obj_delete_async(old);
}
}
