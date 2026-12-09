#pragma once
#include <lvgl.h>
#include <stdint.h>
#include <string>
#include "NumericInput.h"
#include "Recipe.h"

namespace smart_mixer {
// Logical actions only. Hardware adapters own validation, execution and replies.
enum class Action { Connect, Disconnect, Status, Stop, Home, Encoder, Move,
                    Dose, PumpOn, PumpOff, Prime, Measure, CheckDose, SaveRate,
                    HeightStart, HeightMark, HeightStop, HeightShow, HeightClear,
                    MainMenu, Service, Recipes, NewRecipe, EditRecipe, SaveRecipe,
                    RemoveRecipe, PrepareRecipe,
                    // Priming and washing page (user maintenance, not service).
                    Care, CarePrime, WashSolution, WashWater, SaveChannelName,
                    // Line priming calibration: start, "liquid arrived" (adapter measures time).
                    CalibratePrime, PrimeArrived, PrimeMeasured,
                    // Run a pump for value seconds (Arduino-timed).
                    RunFor,
                    // Leave encoder mode.
                    EncoderOff, StorageFormat, Ingredients, CancelIngredientEdit, SaveIngredient, RemoveIngredient,
                    PhoneOpen, PhoneOn, PhoneOff };
struct Command { Action action; int pump; float value; };
typedef void (*CommandHandler)(void *, const Command &);
// Assign an ingredient ID to a physical pump (1, 2 or 3); 0 clears it.
typedef void (*ChannelHandler)(void *, int pump, uint32_t ingredientId);

class MixerUi {
public:
  void create(CommandHandler handler, void *context);
  void setConnection(bool connected, bool working, const char *message);
  void setStatus(const char *text);
  void setLog(const char *text);
  void setPort(const char *text);
  const char *port() const;
  void showTab(unsigned index);
  void request(const Command &command);
  void showMain();
  void showRecipes();
  void showNewRecipe() { dispatch(Action::NewRecipe, 0); }
  void showCare();
  lv_obj_t *careRoot() const { return care_; }
  void setIngredients(const std::vector<Ingredient> &,const uint32_t assigned[3]);
  void setIngredientHandler(IngredientHandler handler,void *context) { ingredientHandler_=handler;ingredientContext_=context; }
  void ingredientSaved();
  void showIngredients();
  void setChannelNames(const std::string &pump1, const std::string &pump2, const std::string &pump3 = "");
  void setChannelHandler(ChannelHandler handler, void *context);
  void setChannelMessage(const char *message);
  // Calibrated time to fill the line, seconds; 0 = not calibrated.
  void setPrimeTimes(float pump1, float pump2, float pump3 = 0);
  // Common level table from Arduino, one "volume -> microsteps" row per line.
  void showHeightTable(const char *rows);
  // Calibration stored in Arduino's EEPROM (rates and level table), shown on the calibration tab.
  void setEepromInfo(const char *text);
  lv_obj_t *recipeEditorRoot() const { return editor_; }
  void setRecipes(const std::vector<Recipe> &recipes);
  void setRecipeHandler(RecipeHandler handler, void *context);
  void setRecipeMessage(const char *message);
  // Called from the Check handler: cooking is not possible, show why.
  void rejectRecipe(const char *reason);
  void setCooking(bool ready, bool busy, const char *message, int percent);
  void setCalibrating(bool active);
  void dismissDialogs();
  void setMaintenanceRequired(bool required);
  lv_obj_t *serviceRoot() const { return tabs_; }
  void setPhoneState(bool enabled,const char *ssid="",const char *password="");
  bool catalogEditing() const { return visiblePage_==editor_||visiblePage_==ingredientsPage_||visiblePage_==care_; }
private:
  struct Binding { MixerUi *ui; Action action; int pump; };
  Binding bindings_[128]{};
  unsigned count_ = 0;
  CommandHandler handler_ = nullptr;
  void *context_ = nullptr;
  lv_obj_t *maintenance_ = nullptr;
  lv_obj_t *phonePage_=nullptr,*phoneQr_=nullptr,*phoneSiteQr_=nullptr,*phoneOn_=nullptr,*phoneOff_=nullptr;
  std::string phoneQrData_;
  lv_obj_t *tabs_ = nullptr, *connection_ = nullptr, *status_ = nullptr;
  lv_obj_t *back_ = nullptr, *statusButton_ = nullptr, *stopButton_ = nullptr;
  lv_obj_t *visiblePage_ = nullptr;
  bool calibrating_ = false;
  lv_obj_t *log_ = nullptr, *port_ = nullptr, *pump_ = nullptr;
  lv_obj_t *statusBox_ = nullptr, *logBox_ = nullptr;
  lv_obj_t *eepromInfo_ = nullptr;
  NumericInput volume_[3], steps_, grams_;
  lv_obj_t *controls_[64]{};
  unsigned controlCount_ = 0;
  bool working_ = false;
  lv_obj_t *main_ = nullptr, *catalog_ = nullptr, *editor_ = nullptr, *details_ = nullptr, *ingredientsPage_ = nullptr;
  lv_obj_t *recipeCards_ = nullptr, *recipePages_ = nullptr, *detailTitle_ = nullptr, *recipeDetails_ = nullptr, *recipeMessage_ = nullptr;
  lv_obj_t *recipeName_ = nullptr, *progress_ = nullptr;
  lv_obj_t *firstPump_ = nullptr, *recipeMode_ = nullptr;
  lv_obj_t *pumpTitles_[3]{}, *editorPumpLabels_[3]{};
  lv_obj_t *care_ = nullptr, *careChannel_ = nullptr, *channelIngredient_ = nullptr;
  lv_obj_t *primePump_ = nullptr;
  lv_obj_t *recipeIngredient_[3] = {};
  lv_obj_t *ingredientList_ = nullptr, *ingredientName_ = nullptr;
  lv_obj_t *ingredientSave_ = nullptr, *ingredientCancel_ = nullptr, *ingredientDelete_ = nullptr;
  lv_obj_t *ingredientSwatches_[12]={},*ingredientColorPreview_=nullptr;
  uint32_t ingredientColor_=0xF4C95D;
  std::vector<Ingredient> ingredients_;
  uint32_t assigned_[3] = {}, editingIngredientId_ = 0, selectedRecipeId_ = 0;
  IngredientHandler ingredientHandler_ = nullptr;
  void *ingredientContext_ = nullptr;
  NumericInput washPasses_;
  lv_obj_t *primeInfo_ = nullptr;
  float primeTimes_[3]{};
  std::string channels_[3];
  ChannelHandler channelHandler_ = nullptr;
  void *channelContext_ = nullptr;
  lv_obj_t *recipeButtons_[3]{};
  NumericInput recipeMl1_, recipeMl2_, recipeMl3_;
  std::vector<Recipe> recipes_;
  uint32_t editingId_ = 0;
  bool recipeReady_ = false, cooking_ = false, recipeRejected_ = false;
  Recipe pendingRecipe_;
  RecipeAction pendingRecipeAction_ = RecipeAction::Prepare;
  RecipeHandler recipeHandler_ = nullptr;
  void *recipeContext_ = nullptr;
  Command pending_{Action::Status, 0, 0};
  lv_obj_t *button(lv_obj_t *, const char *, int, int, int, Action, int = 0, bool = true);
  static void clicked(lv_event_t *);
  static void confirmed(lv_event_t *);
  void dispatch(Action action, int pump);
  void showPage(lv_obj_t *page);
  void updateNavigation();
  void showNotice(const char *message);
  void createRecipePages(lv_obj_t *screen);
  void createIngredientsPage(lv_obj_t *);
  void createPhonePage(lv_obj_t *);
  void refreshIngredientList();
  void refreshRecipeCards();
  void updateRecipePage();
  void updateIngredientEdit();
  void updateIngredientColor();
  uint32_t selectedIngredient(lv_obj_t *) const;
  std::string ingredientName(uint32_t) const;
  std::string recipeSummary(const Recipe &) const;
  void selectIngredient(lv_obj_t *,uint32_t);
  void createCarePage(lv_obj_t *screen);
  void refreshChannels();
  std::string pumpName(int pump) const;
  void askConfirmation(const char *title, const char *text);
  static void careChannelChanged(lv_event_t *);
  void updatePrimeInfo();
  void updateRecipeDetails();
  const Recipe *selectedRecipe() const;
  static void recipeConfirmed(lv_event_t *);
};
}
