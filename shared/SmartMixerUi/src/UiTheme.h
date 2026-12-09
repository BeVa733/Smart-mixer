#pragma once
#include <lvgl.h>

namespace smart_mixer { namespace ui_theme {
constexpr uint32_t background=0x101827, surface=0x1B2A3D, text=0xF5F7FC;
constexpr uint32_t muted=0x9BAFC7, teal=0x1A4A52, purple=0x3C3150, green=0x274536;
inline void button(lv_obj_t *o,uint32_t color=teal) {
  lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
  lv_obj_set_style_bg_color(o,lv_color_hex(0x304B62),LV_STATE_PRESSED);
  lv_obj_set_style_text_color(o,lv_color_hex(text),0);
  lv_obj_set_style_bg_color(o,lv_color_hex(surface),LV_STATE_DISABLED);
  lv_obj_set_style_text_color(o,lv_color_hex(muted),LV_STATE_DISABLED);
  lv_obj_set_style_color_filter_opa(o,0,LV_STATE_DISABLED);
  lv_obj_set_style_radius(o,14,0); lv_obj_set_style_shadow_width(o,0,0);
  lv_obj_set_style_border_width(o,1,0); lv_obj_set_style_border_color(o,lv_color_hex(0x496078),0);
  lv_obj_set_style_border_opa(o,LV_OPA_30,0);
}
inline void field(lv_obj_t *o) {
  lv_obj_set_style_bg_color(o,lv_color_hex(surface),0);
  lv_obj_set_style_text_color(o,lv_color_hex(text),0);
  lv_obj_set_style_border_color(o,lv_color_hex(0x3A516B),0);
  lv_obj_set_style_radius(o,12,0);
}
inline void page(lv_obj_t *o) {
  lv_obj_set_style_bg_color(o,lv_color_hex(background),0);
  lv_obj_set_style_text_color(o,lv_color_hex(text),0);
  lv_obj_set_style_pad_all(o,0,0);lv_obj_set_style_border_width(o,0,0);
  lv_obj_set_style_radius(o,0,0);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
}
inline void tree(lv_obj_t *o) {
  if(lv_obj_check_type(o,&lv_button_class)) button(o);
  if(lv_obj_check_type(o,&lv_textarea_class)) field(o);
  if(lv_obj_check_type(o,&lv_dropdown_class)) {
    lv_dropdown_set_symbol(o,"v");field(o);auto *list=lv_dropdown_get_list(o);field(list);
    lv_obj_set_style_bg_color(list,lv_color_hex(teal),LV_PART_SELECTED);
    lv_obj_set_style_text_color(list,lv_color_hex(text),LV_PART_SELECTED);
  }
  if(lv_obj_check_type(o,&lv_label_class)) lv_obj_set_style_text_color(o,lv_color_hex(text),0);
  for(unsigned i=0;i<lv_obj_get_child_count(o);++i) tree(lv_obj_get_child(o,i));
}
inline void dialog(lv_obj_t *o) {
  lv_obj_set_style_bg_color(o,lv_color_hex(surface),0);
  lv_obj_set_style_text_color(o,lv_color_hex(text),0);lv_obj_set_style_radius(o,20,0);
  for(unsigned i=0;i<lv_obj_get_child_count(o);++i) {
    auto *part=lv_obj_get_child(o,i);
    lv_obj_set_style_bg_color(part,lv_color_hex(surface),0);
    lv_obj_set_style_text_color(part,lv_color_hex(text),0); tree(part);
  }
}
} }
