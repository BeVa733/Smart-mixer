#include <Arduino.h>
#include <DiagnosticLink.h>
#ifdef SMART_MIXER_EXECUTION
#include <ExecutionLink.h>
#endif
#ifdef SMART_MIXER_FULL_UI
#include "PanelApp.h"
#include <esp_heap_caps.h>
static void *uiMemoryPool=nullptr;
extern "C" void *smart_mixer_lvgl_pool_alloc(size_t) { return uiMemoryPool; }
#endif
#include <Wire.h>

#include <esp_err.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <lvgl.h>
#include "RgbFrameSync.h"
#include "RgbRefreshGate.h"

namespace {

using namespace smart_mixer::protocol;
Transport linkTransport;
#ifdef SMART_MIXER_EXECUTION
ExecutionClient linkClient;
#else
DiagnosticClient linkClient;
#endif
#ifdef SMART_MIXER_FULL_UI
PanelApp panelApp(linkClient);
#endif
uint32_t vsyncFailures = 0;
char startupError[80] = "NONE";
bool pingFromUi = false;

struct EspWriter {
  size_t tryWrite(const char *bytes, size_t length) {
    const int freeBytes = Serial0.availableForWrite();
    if (freeBytes <= 0)
      return 0;
    const size_t count = length < static_cast<size_t>(freeBytes)
                             ? length
                             : static_cast<size_t>(freeBytes);
    return Serial0.write(reinterpret_cast<const uint8_t *>(bytes), count);
  }
} linkWriter;

constexpr uint16_t SCREEN_WIDTH = 800;
constexpr uint16_t SCREEN_HEIGHT = 480;
// 20 MHz (~41 Hz) leaves bandwidth for Wi-Fi/Flash/PSRAM. Porches/polarities
// remain the verified Rev3 values. The larger bounce pair tolerates IRQ jitter.
constexpr uint32_t PIXEL_CLOCK_HZ = 20000000;
constexpr uint16_t BOUNCE_BUFFER_LINES = 16;
constexpr size_t RGB565_BYTES_PER_PIXEL = 2;
constexpr size_t FRAME_BUFFER_BYTES =
    SCREEN_WIDTH * SCREEN_HEIGHT * RGB565_BYTES_PER_PIXEL;
constexpr uint8_t BACKLIGHT_PIN = 2;

constexpr uint8_t I2C_SDA_PIN = 19;
constexpr uint8_t I2C_SCL_PIN = 20;
constexpr uint32_t I2C_FREQUENCY = 400000;

constexpr uint8_t PCA9557_ADDRESS = 0x18;
constexpr uint8_t PCA9557_OUTPUT_REGISTER = 0x01;
constexpr uint8_t PCA9557_CONFIG_REGISTER = 0x03;

constexpr uint8_t GT911_PRIMARY_ADDRESS = 0x5D;
constexpr uint8_t GT911_SECONDARY_ADDRESS = 0x14;
constexpr uint16_t GT911_STATUS_REGISTER = 0x814E;
constexpr uint16_t GT911_FIRST_POINT_REGISTER = 0x814F;

class CrowPanelRgbDisplay {
public:
  bool begin() {
    esp_lcd_rgb_panel_config_t config = {};
    config.clk_src = LCD_CLK_SRC_PLL160M;
    config.timings.pclk_hz = PIXEL_CLOCK_HZ;
    config.timings.h_res = SCREEN_WIDTH;
    config.timings.v_res = SCREEN_HEIGHT;
    config.timings.hsync_pulse_width = 48;
    config.timings.hsync_back_porch = 40;
    config.timings.hsync_front_porch = 40;
    config.timings.vsync_pulse_width = 31;
    config.timings.vsync_back_porch = 13;
    config.timings.vsync_front_porch = 1;
    config.timings.flags.hsync_idle_low = 0;
    config.timings.flags.vsync_idle_low = 0;
    config.timings.flags.de_idle_high = 0;
    config.timings.flags.pclk_active_neg = 1;
    config.timings.flags.pclk_idle_high = 0;

    config.data_width = 16;
    config.bits_per_pixel = 16;
    config.num_fbs = 2;
    config.bounce_buffer_size_px = SCREEN_WIDTH * BOUNCE_BUFFER_LINES;
    config.dma_burst_size = 64;
    config.hsync_gpio_num = 39;
    config.vsync_gpio_num = 40;
    config.de_gpio_num = 41;
    config.pclk_gpio_num = 0;
    config.disp_gpio_num = -1;

    const int8_t dataPins[16] = {
        15, 7,  6,  5,  4,     // B0-B4
        9,  46, 3,  8,  16, 1, // G0-G5
        14, 21, 47, 48, 45,    // R0-R4
    };
    for (uint8_t index = 0; index < 16; ++index) {
      config.data_gpio_nums[index] = dataPins[index];
    }
    config.flags.fb_in_psram = 1;

    esp_err_t result = esp_lcd_new_rgb_panel(&config, &panelHandle_);
    if (result == ESP_OK) {
      esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
      callbacks.on_vsync = onVSync;
      callbacks.on_frame_buf_complete = onFrameComplete;
      result = esp_lcd_rgb_panel_register_event_callbacks(panelHandle_,
                                                          &callbacks, this);
    }
    if (result == ESP_OK) {
      result = esp_lcd_panel_reset(panelHandle_);
    }
    if (result == ESP_OK) {
      result = esp_lcd_panel_init(panelHandle_);
    }
    if (result == ESP_OK) {
      result = esp_lcd_rgb_panel_get_frame_buffer(
          panelHandle_, 2, reinterpret_cast<void **>(&frameBuffers_[0]),
          reinterpret_cast<void **>(&frameBuffers_[1]));
    }
    if (result != ESP_OK) {
      snprintf(startupError, sizeof(startupError), "RGB: %s",
               esp_err_to_name(result));
      return false;
    }

    memset(frameBuffers_[0], 0, FRAME_BUFFER_BYTES);
    memset(frameBuffers_[1], 0, FRAME_BUFFER_BYTES);
    return true;
  }

  uint8_t *frameBuffer(uint8_t index) const {
    return index < 2 ? frameBuffers_[index] : nullptr;
  }

  void attach(lv_display_t *lvDisplay) { refreshGate_.attach(lvDisplay); }
  bool present(lv_display_t *lvDisplay,uint8_t *buffer) {
    if ((buffer != frameBuffers_[0] && buffer != frameBuffers_[1]) || !refreshGate_.queued(lvDisplay)) {
      refreshGate_.fail();
      return false;
    }
    const esp_err_t result = esp_lcd_panel_draw_bitmap(
        panelHandle_, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, buffer);
    if (result != ESP_OK) {
      refreshGate_.fail();
      return false;
    }
    const uint32_t now=millis();
    portENTER_CRITICAL(&syncMux_);sync_.submitted(now);portEXIT_CRITICAL(&syncMux_);
    return true;
  }

  // Called on the UI thread, never from an ISR. Only the refresh timer is
  // paused; input timers and UART remain serviced while a frame is pending.
  void service() {
    if(refreshGate_.failed()||!refreshGate_.pending()) return;
    const uint32_t now=millis();
    portENTER_CRITICAL(&syncMux_);const auto result=sync_.poll(now);portEXIT_CRITICAL(&syncMux_);
    if(result==RgbFrameSync::Timeout) ++vsyncFailures;
    if(result!=RgbFrameSync::Complete) return;
    refreshGate_.complete();
    if(!lit_) { digitalWrite(BACKLIGHT_PIN,HIGH);lit_=true; }
  }

private:
  static bool IRAM_ATTR onVSync(esp_lcd_panel_handle_t,
                                const esp_lcd_rgb_panel_event_data_t *,
                                void *userContext) {
    auto *self = static_cast<CrowPanelRgbDisplay *>(userContext);
    portENTER_CRITICAL_ISR(&self->syncMux_);self->sync_.onVsync();portEXIT_CRITICAL_ISR(&self->syncMux_);
    return false;
  }
  static bool IRAM_ATTR onFrameComplete(esp_lcd_panel_handle_t,
                                      const esp_lcd_rgb_panel_event_data_t *,void *context) {
    auto *self=static_cast<CrowPanelRgbDisplay *>(context);
    portENTER_CRITICAL_ISR(&self->syncMux_);self->sync_.onFrameComplete();portEXIT_CRITICAL_ISR(&self->syncMux_);
    return false;
  }

  esp_lcd_panel_handle_t panelHandle_ = nullptr;
  uint8_t *frameBuffers_[2] = {nullptr, nullptr};
  RgbFrameSync sync_;
  portMUX_TYPE syncMux_=portMUX_INITIALIZER_UNLOCKED;
  RgbRefreshGate refreshGate_;
  bool lit_=false;
};

CrowPanelRgbDisplay display;
uint8_t touchAddress = 0;
bool touchPressed = false;
uint16_t touchX = 0;
uint16_t touchY = 0;
bool uiReady = false;
lv_obj_t *button = nullptr;
lv_obj_t *buttonLabel = nullptr;
lv_obj_t *counterLabel = nullptr;
lv_obj_t *linkLabel = nullptr;
lv_obj_t *motionLabel = nullptr;
lv_obj_t *metricsLabel = nullptr;
lv_obj_t *errorLabel = nullptr;
uint32_t pressCount = 0;

bool i2cWrite8(uint8_t address, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool i2cDevicePresent(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool gt911Read(uint16_t reg, uint8_t *data, size_t length) {
  if (touchAddress == 0 || data == nullptr || length == 0) {
    return false;
  }

  Wire.beginTransmission(touchAddress);
  Wire.write(static_cast<uint8_t>(reg >> 8));
  Wire.write(static_cast<uint8_t>(reg & 0xFF));
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  const size_t received = Wire.requestFrom(touchAddress, length, true);
  if (received != length) {
    while (Wire.available()) {
      Wire.read();
    }
    return false;
  }

  for (size_t i = 0; i < length; ++i) {
    data[i] = Wire.read();
  }
  return true;
}

bool gt911Write8(uint16_t reg, uint8_t value) {
  if (touchAddress == 0) {
    return false;
  }

  Wire.beginTransmission(touchAddress);
  Wire.write(static_cast<uint8_t>(reg >> 8));
  Wire.write(static_cast<uint8_t>(reg & 0xFF));
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool initializeRevision3Signals() {
  // Rev 3 routes GT911 reset and interrupt selection through the PCA9557.
  if (!i2cWrite8(PCA9557_ADDRESS, PCA9557_CONFIG_REGISTER, 0x00)) {
    return false;
  }
  if (!i2cWrite8(PCA9557_ADDRESS, PCA9557_OUTPUT_REGISTER, 0x00)) {
    return false;
  }

  delay(20);

  if (!i2cWrite8(PCA9557_ADDRESS, PCA9557_OUTPUT_REGISTER, 0x01)) {
    return false;
  }

  delay(100);

  // IO0 remains an output driven high; IO1 becomes the GT911 interrupt input.
  return i2cWrite8(PCA9557_ADDRESS, PCA9557_CONFIG_REGISTER, 0x02);
}

bool initializeTouch() {
  if (i2cDevicePresent(GT911_PRIMARY_ADDRESS)) {
    touchAddress = GT911_PRIMARY_ADDRESS;
  } else if (i2cDevicePresent(GT911_SECONDARY_ADDRESS)) {
    touchAddress = GT911_SECONDARY_ADDRESS;
  } else {
    return false;
  }

  return true;
}

void pollTouchController() {
  uint8_t status = 0;
  if (!gt911Read(GT911_STATUS_REGISTER, &status, 1)) {
    touchPressed = false;
    return;
  }

  if ((status & 0x80U) == 0) {
    return;
  }

  const uint8_t touchCount = status & 0x0FU;
  if (touchCount > 0 && touchCount <= 5) {
    uint8_t point[8] = {};
    if (gt911Read(GT911_FIRST_POINT_REGISTER, point, sizeof(point))) {
      const uint16_t rawX = static_cast<uint16_t>(point[1]) |
                            (static_cast<uint16_t>(point[2]) << 8);
      const uint16_t rawY = static_cast<uint16_t>(point[3]) |
                            (static_cast<uint16_t>(point[4]) << 8);

      // The official Rev 3 example's two inversions cancel each other, so the
      // final LVGL coordinates are the GT911's native X/Y coordinates.
      touchX = constrain(rawX, 0U, SCREEN_WIDTH - 1U);
      touchY = constrain(rawY, 0U, SCREEN_HEIGHT - 1U);
      touchPressed = true;
    } else {
      touchPressed = false;
    }
  } else {
    touchPressed = false;
  }

  gt911Write8(GT911_STATUS_REGISTER, 0);
}

void displayFlush(lv_display_t *lvDisplay, const lv_area_t *area,
                  uint8_t *pixelMap) {
  (void)area;
  if (!display.present(lvDisplay,pixelMap)) {
    ++vsyncFailures;
  }
}

void touchRead(lv_indev_t *, lv_indev_data_t *data) {
  pollTouchController();
  data->state = touchPressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (touchPressed) {
    data->point.x = touchX;
    data->point.y = touchY;
  }
}

#ifdef SMART_MIXER_EXECUTION
lv_obj_t *motionButtons[14] = {};
const int controlActions[] = {0,10,-10,2,101,102,103,201,202,203,301,302,303,304};
lv_obj_t *confirmation = nullptr;
int pendingMotion = 0;
uint32_t confirmationSession = 0;
void motionClicked(lv_event_t *event) {
  const int action = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
  if (action == 2) { linkClient.requestStop(); return; }
  if (!linkClient.ready() || linkClient.busy() || confirmation) return;
  pendingMotion = action;
  confirmationSession = linkClient.session();
  confirmation = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(confirmation, "Confirm operation");
  const char *notice = action == 0 ? "HOME moves UP to the limit. Clear the mechanism." :
    action < 100 ? "Move 10 microsteps. Clear the mechanism." :
    action < 200 ? "Run pump for 1 second. Place a container under the outlet." :
    action < 300 ? "Dose 5 ml using Arduino calibration. Place a container." :
    "Prepare 20 ml P1 + 20 ml P2 using Arduino calibration. Place the calibrated glass. The shaft moves and homes after pouring.";
  lv_msgbox_add_text(confirmation, notice);
  auto *yes = lv_msgbox_add_footer_button(confirmation, "START");
  lv_obj_add_event_cb(yes, [](lv_event_t *) {
    if (linkClient.ready() && linkClient.session() == confirmationSession) {
      if (pendingMotion == 0) linkClient.requestHome();
      else if (pendingMotion < 100) linkClient.requestMove(pendingMotion);
      else if (pendingMotion < 200) linkClient.requestRunFor(static_cast<uint8_t>(pendingMotion-100),1000);
      else if (pendingMotion < 300) linkClient.requestDose(static_cast<uint8_t>(pendingMotion-200),5000);
      else linkClient.requestMix(20000,20000,static_cast<uint8_t>(pendingMotion%2 ? 1 : 2),pendingMotion<303);
    }
    lv_msgbox_close(confirmation); confirmation = nullptr;
  }, LV_EVENT_CLICKED, nullptr);
  auto *cancel = lv_msgbox_add_footer_button(confirmation, "CANCEL");
  lv_obj_add_event_cb(cancel, [](lv_event_t *) {
    lv_msgbox_close(confirmation); confirmation = nullptr;
  }, LV_EVENT_CLICKED, nullptr);
}
#else
void buttonClicked(lv_event_t *) {
  ++pressCount;
  pingFromUi = true;
}
#endif

void createTouchTestScreen() {
  lv_obj_t *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x0F172A), LV_PART_MAIN);

  lv_obj_t *title = lv_label_create(screen);
  lv_label_set_text(title, "SMART MIXER");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_28, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, lv_color_hex(0xF8FAFC), LV_PART_MAIN);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

  lv_obj_t *subtitle = lv_label_create(screen);
#ifdef SMART_MIXER_EXECUTION
  lv_label_set_text(subtitle, "EXEC6 / motion, pumps and recipe tests");
#else
  lv_label_set_text(subtitle, "UART diagnostics / 19200 8N1 / protocol v1");
#endif
  lv_obj_set_style_text_color(subtitle, lv_color_hex(0x94A3B8), LV_PART_MAIN);
  lv_obj_align(subtitle, LV_ALIGN_TOP_MID, 0, 65);

  lv_obj_t **labels[] = {&linkLabel, &motionLabel, &metricsLabel, &errorLabel};
#ifdef SMART_MIXER_EXECUTION
  const int y[] = {95,135,190,235};
#else
  const int y[] = {105,155,225,285};
#endif
  for (size_t i = 0; i < 4; ++i) {
    *labels[i] = lv_label_create(screen);
    lv_obj_set_width(*labels[i], 760);
    lv_obj_set_style_text_align(*labels[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(*labels[i], lv_color_hex(0xE2E8F0),
                                LV_PART_MAIN);
    lv_label_set_text(*labels[i], "Waiting...");
    lv_obj_align(*labels[i], LV_ALIGN_TOP_MID, 0, y[i]);
  }

#ifdef SMART_MIXER_EXECUTION
  const char *names[] = {"HOME","UP 10","DOWN 10","STOP",
    "P1: 1 sec","P2: 1 sec","P3: 1 sec","P1: 5 ml","P2: 5 ml","P3: 5 ml",
    "Layers 1>2","Layers 2>1","Mix 1>2","Mix 2>1"};
  for (unsigned i=0;i<14;++i) {
    auto *control=lv_button_create(screen);
    lv_obj_set_size(control,175,40);
    lv_obj_set_pos(control,20+(i%4)*195,280+(i/4)*44);
    lv_obj_set_style_bg_color(control,lv_color_hex(i==3 ? 0xB91C1C : 0x2563EB),0);
    auto *label=lv_label_create(control); lv_label_set_text(label,names[i]); lv_obj_center(label);
    lv_obj_add_event_cb(control,motionClicked,LV_EVENT_CLICKED,
                       reinterpret_cast<void *>(static_cast<intptr_t>(controlActions[i])));
    motionButtons[i]=control;
  }
  counterLabel=lv_label_create(screen);
  lv_label_set_text(counterLabel,"Reading Arduino calibration...");
  lv_obj_align(counterLabel,LV_ALIGN_BOTTOM_MID,0,-8);
#else
  button = lv_button_create(screen);
  lv_obj_set_size(button, 260, 70);
  lv_obj_align(button, LV_ALIGN_BOTTOM_MID, 0, -55);
  lv_obj_set_style_radius(button, 20, LV_PART_MAIN);
  lv_obj_set_style_bg_color(button, lv_color_hex(0x2563EB), LV_PART_MAIN);
  lv_obj_add_event_cb(button, buttonClicked, LV_EVENT_CLICKED, nullptr);

  buttonLabel = lv_label_create(button);
  lv_label_set_text(buttonLabel, "SEND PING");
  lv_obj_set_style_text_font(buttonLabel, &lv_font_montserrat_28, LV_PART_MAIN);
  lv_obj_center(buttonLabel);

  counterLabel = lv_label_create(screen);
  lv_label_set_text(counterLabel, "Touches: 0");
  lv_obj_set_style_text_color(counterLabel, lv_color_hex(0xE2E8F0),
                              LV_PART_MAIN);
  lv_obj_align(counterLabel, LV_ALIGN_BOTTOM_MID, 0, -15);
#endif
}

void setLabelIfChanged(lv_obj_t *label, const char *text) {
  if (strcmp(lv_label_get_text(label), text) != 0)
    lv_label_set_text(label, text);
}

void updateDiagnosticsScreen(uint32_t now) {
  static uint32_t updatedAt = 0;
  if (now - updatedAt < 200)
    return;
  updatedAt = now;
#ifdef SMART_MIXER_EXECUTION
  char text[180];
  snprintf(text, sizeof(text), "%s / EXEC6 / session %lu",
           linkClient.ready() ? "CONNECTED" : "CONNECTING",
           static_cast<unsigned long>(linkClient.session()));
  setLabelIfChanged(linkLabel, text);
  char position[24] = "unknown";
  if (linkClient.ready() && linkClient.homed()) snprintf(position, sizeof(position), "%ld", static_cast<long>(linkClient.position()));
  snprintf(text, sizeof(text), "Homed: %s / limit: %s / position: %s / busy: %s",
           linkClient.ready() && linkClient.homed() ? "yes" : "no",
           linkClient.ready() ? (linkClient.limit() ? "active" : "free") : "unknown",
           position, linkClient.busy() ? "yes" : "no");
  setLabelIfChanged(motionLabel, text);
  for (unsigned i=0;i<14;++i) {
    const bool enabled=i==3 || (linkClient.ready() && !linkClient.busy() &&
                      (i==0 || linkClient.homed()));
    if (enabled) lv_obj_remove_state(motionButtons[i], LV_STATE_DISABLED);
    else lv_obj_add_state(motionButtons[i], LV_STATE_DISABLED);
  }
  // A confirmation from an old/disconnected session must never start movement.
  if (confirmation && (!linkClient.ready() || linkClient.session() != confirmationSession)) {
    lv_msgbox_close(confirmation); confirmation = nullptr;
  }
  const auto &rx = linkTransport.received();
  snprintf(text, sizeof(text), "RX %lu / TX %lu / CRC %lu / drops %lu / VSYNC %lu",
           static_cast<unsigned long>(rx.frames), static_cast<unsigned long>(linkTransport.sent()),
           static_cast<unsigned long>(rx.invalidChecksum), static_cast<unsigned long>(linkTransport.dropped()),
           static_cast<unsigned long>(vsyncFailures));
  setLabelIfChanged(metricsLabel, text);
  snprintf(text, sizeof(text), "%s %u%% / pump %u / %s", linkClient.operationPhase(), linkClient.progress(), linkClient.pump(), linkClient.message());
  setLabelIfChanged(errorLabel,text);
  if(linkClient.ready() && linkClient.calibrationKnown())
    snprintf(text,sizeof(text),"P1 %.3f / P2 %.3f / P3 %.3f ml/s / points %u",
             linkClient.rateUlPerSecond(1)/1000.0,linkClient.rateUlPerSecond(2)/1000.0,linkClient.rateUlPerSecond(3)/1000.0,linkClient.heightCount());
  else snprintf(text,sizeof(text),"Calibration unavailable / no automatic restart");
  setLabelIfChanged(counterLabel,text);
#else
  const char *state = "OFFLINE";
  switch (linkClient.state()) {
  case LinkState::Hello:
    state = "HELLO";
    break;
  case LinkState::Opening:
    state = "OPENING";
    break;
  case LinkState::Synchronizing:
    state = "SYNC STATUS";
    break;
  case LinkState::Ready:
    state = "CONNECTED / MOTION DIAG v1";
    break;
  case LinkState::Offline:
    break;
  }
  char text[180];
  snprintf(text, sizeof(text), "%s / session %lu", state,
           static_cast<unsigned long>(linkClient.session()));
  setLabelIfChanged(linkLabel, text);
  if (linkClient.state() == LinkState::Ready) {
    const auto &m = linkClient.motion();
    char position[24] = "unknown";
    if (m.homed)
      snprintf(position, sizeof(position), "%ld",
               static_cast<long>(m.position));
    snprintf(text, sizeof(text),
             "Homed: %s / limit: %s / position: %s\nPumps: %s / %s (read-only)",
             m.homed ? "yes" : "no", m.upperLimit ? "active" : "free", position,
             m.pump1 ? "ON" : "OFF", m.pump2 ? "ON" : "OFF");
  } else {
    snprintf(text, sizeof(text),
             "Arduino status unavailable / no actuator commands");
  }
  setLabelIfChanged(motionLabel, text);
  const auto &rx = linkTransport.received();
  snprintf(text, sizeof(text),
           "RTT %lu ms / RX %lu / TX %lu\nCRC %lu / drops %lu / timeouts %lu",
           static_cast<unsigned long>(linkClient.rttMs()),
           static_cast<unsigned long>(rx.frames),
           static_cast<unsigned long>(linkTransport.sent()),
           static_cast<unsigned long>(rx.invalidChecksum),
           static_cast<unsigned long>(linkTransport.dropped()),
           static_cast<unsigned long>(linkClient.timeouts()));
  setLabelIfChanged(metricsLabel, text);
  const uint32_t parseErrors = rx.invalidFormat + rx.unsupportedVersion +
                               rx.invalidNumber + rx.invalidField +
                               rx.overflow + rx.timeout;
  snprintf(
      text, sizeof(text), "Last: %s / parse %lu / unexpected %lu / VSYNC %lu",
      strcmp(startupError, "NONE") == 0 ? linkClient.lastError() : startupError,
      static_cast<unsigned long>(parseErrors),
      static_cast<unsigned long>(linkClient.unexpected()),
      static_cast<unsigned long>(vsyncFailures));
  setLabelIfChanged(errorLabel, text);
  snprintf(text, sizeof(text), "Touches: %lu / PONG: %lu",
           static_cast<unsigned long>(pressCount),
           static_cast<unsigned long>(linkClient.pongs()));
  setLabelIfChanged(counterLabel, text);
#endif
}

bool initializeLvgl() {
#ifdef SMART_MIXER_FULL_UI
  uiMemoryPool=heap_caps_malloc(LV_MEM_SIZE,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!uiMemoryPool) { snprintf(startupError,sizeof(startupError),"LVGL PSRAM pool unavailable"); return false; }
#endif
  lv_init();
  lv_tick_set_cb(millis);

  auto *frameBuffer0 = display.frameBuffer(0);
  auto *frameBuffer1 = display.frameBuffer(1);
  if (frameBuffer0 == nullptr || frameBuffer1 == nullptr) {
    snprintf(startupError, sizeof(startupError),
             "RGB framebuffers unavailable");
    return false;
  }

  lv_display_t *lvDisplay = lv_display_create(SCREEN_WIDTH, SCREEN_HEIGHT);
  display.attach(lvDisplay);
  lv_display_set_color_format(lvDisplay, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(lvDisplay, displayFlush);
  // esp_lcd initially scans framebuffer 0. Start drawing into framebuffer 1.
  lv_display_set_buffers(lvDisplay, frameBuffer1, frameBuffer0,
                         FRAME_BUFFER_BYTES, LV_DISPLAY_RENDER_MODE_FULL);

  lv_indev_t *input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, touchRead);

#ifdef SMART_MIXER_FULL_UI
  panelApp.begin();
#else
  createTouchTestScreen();
#endif
  return true;
}

} // namespace

void setup() {
  // UART0 has one owner. ROM boot output may still exist; the parser ignores
  // it.
  esp_log_level_set("*", ESP_LOG_NONE);
  Serial0.setDebugOutput(false);
  Serial0.setRxBufferSize(1024);
  Serial0.begin(kLinkBaud, SERIAL_8N1, 44, 43);
  delay(300);

  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, LOW);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, I2C_FREQUENCY);
  if (!initializeRevision3Signals()) {
    snprintf(startupError, sizeof(startupError),
             "PCA9557 initialization failed");
    return;
  }

  if (!display.begin()) {
    snprintf(startupError, sizeof(startupError),
             "RGB display initialization failed");
    return;
  }

  if (!initializeTouch()) {
    snprintf(startupError, sizeof(startupError), "GT911 was not found");
  }

  if (!initializeLvgl()) {
    snprintf(startupError, sizeof(startupError), "LVGL initialization failed");
    return;
  }

  lv_timer_handler();
  uiReady = true;
}

void loop() {
  if (uiReady) {
    const uint32_t now = millis();
    linkTransport.receive(Serial0, now, [](const Packet &packet, uint32_t at) {
      linkClient.handle(packet, at, linkTransport);
#ifdef SMART_MIXER_FULL_UI
      panelApp.packet(packet);
#endif
    });
    #ifndef SMART_MIXER_EXECUTION
    if (pingFromUi) {
      pingFromUi = false;
      linkClient.requestPing();
    }
    #endif
    // esp_random() without RF is sufficient for diagnostic collision avoidance,
    // not a cryptographic identity or a persisted exactly-once operation ID.
    linkClient.tick(now, esp_random(), linkTransport);
    linkTransport.transmit(linkWriter);
#ifdef SMART_MIXER_FULL_UI
    panelApp.poll(now,vsyncFailures,&linkTransport);
#else
    updateDiagnosticsScreen(now);
#endif
    display.service();
    lv_timer_handler();
  }
  delay(5);
}
