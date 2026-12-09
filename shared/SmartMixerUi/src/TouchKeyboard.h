#pragma once
#include <lvgl.h>
namespace smart_mixer {
// Touch editor overlays a copy of the field; commit passes through its original
// INSERT filter (NumericInput). STOP remains reachable while the editor is open.
class TouchKeyboard {
public:
  void attach(lv_obj_t *root,void (*stop)(void *),void *context);
  void setBusy(bool busy);
private:
  lv_obj_t *overlay_=nullptr,*original_=nullptr,*edit_=nullptr,*keyboard_=nullptr,*stop_=nullptr;
  void (*stopCallback_)(void *)=nullptr;
  void *context_=nullptr;
  bool busy_=false, russian_=true,upper_=false;
  lv_font_t font_{};
  void scan(lv_obj_t *root);
  void open(lv_obj_t *field);
  void close(bool commit);
};
}
