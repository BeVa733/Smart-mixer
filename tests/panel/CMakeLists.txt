cmake_minimum_required(VERSION 3.16)
project(smart_mixer_panel_tests LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
set(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(LVGL_DIR "${REPO}/display_controller/.pio/libdeps/crowpanel_ui/lvgl" CACHE PATH "LVGL 9.2.2 source")
file(READ "${LVGL_DIR}/lv_version.h" LV_VERSION)
if(NOT LV_VERSION MATCHES "LVGL_VERSION_MAJOR 9" OR NOT LV_VERSION MATCHES "LVGL_VERSION_MINOR 2" OR NOT LV_VERSION MATCHES "LVGL_VERSION_PATCH 2")
  message(FATAL_ERROR "Use LVGL 9.2.2, matching CrowPanel")
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
set(LV_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE STRING "" FORCE)
set(LV_CONF_BUILD_DISABLE_EXAMPLES ON CACHE BOOL "" FORCE)
set(LV_CONF_BUILD_DISABLE_DEMOS ON CACHE BOOL "" FORCE)
set(LV_CONF_BUILD_DISABLE_THORVG_INTERNAL ON CACHE BOOL "" FORCE)
add_subdirectory("${LVGL_DIR}" "${CMAKE_BINARY_DIR}/lvgl")
target_link_libraries(lvgl PUBLIC PkgConfig::SDL2 m)
add_executable(panel_tests test_panel.cpp
  ${REPO}/display_controller/src/PanelApp.cpp
  ${REPO}/shared/SmartMixerUi/src/MixerUi.cpp
  ${REPO}/shared/SmartMixerUi/src/NumericInput.cpp
  ${REPO}/shared/SmartMixerUi/src/TouchKeyboard.cpp
  ${REPO}/shared/SmartMixerUi/src/mixer_font_16.c
  ${REPO}/shared/SmartMixerUi/src/mixer_font_title.c
  ${REPO}/shared/SmartMixerUi/src/menu_images.c
  ${REPO}/shared/SmartMixerExecution/src/ExecutionLink.cpp
  ${REPO}/shared/SmartMixerProtocol/src/SmartMixerProtocol.cpp
  ${REPO}/shared/SmartMixerStorage/src/PanelCatalog.cpp
  ${REPO}/shared/SmartMixerStorage/src/PhoneCatalog.cpp)
target_compile_definitions(panel_tests PRIVATE SMART_MIXER_FULL_UI SMART_MIXER_PANEL_UI)
target_include_directories(panel_tests PRIVATE panel_stubs ${REPO}/display_controller/src
  ${REPO}/shared/SmartMixerUi/src ${REPO}/shared/SmartMixerControl/src
  ${REPO}/shared/SmartMixerExecution/src ${REPO}/shared/SmartMixerProtocol/src ${REPO}/shared/SmartMixerStorage/src)
target_link_libraries(panel_tests PRIVATE lvgl)
target_compile_options(panel_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME panel_integration COMMAND panel_tests)
set_tests_properties(panel_integration PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
add_executable(calibration_tests test_calibration.cpp)
target_include_directories(calibration_tests PRIVATE calibration_stubs ${REPO}/motion_controller/include)
target_compile_options(calibration_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME calibration_eeprom COMMAND calibration_tests)
add_executable(motion_power_tests test_motion_power.cpp)
target_include_directories(motion_power_tests PRIVATE motion_stubs ${REPO}/motion_controller/include)
target_compile_options(motion_power_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME motion_power COMMAND motion_power_tests)
add_executable(encoder_input_tests test_encoder_inputs.cpp)
target_include_directories(encoder_input_tests PRIVATE motion_stubs ${REPO}/motion_controller/include)
target_compile_options(encoder_input_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME encoder_inputs COMMAND encoder_input_tests)
add_executable(phone_tests test_phone.cpp
  ${REPO}/shared/SmartMixerStorage/src/PanelCatalog.cpp
  ${REPO}/shared/SmartMixerStorage/src/PhoneCatalog.cpp)
target_include_directories(phone_tests PRIVATE ${REPO}/display_controller/src
  ${REPO}/shared/SmartMixerStorage/src ${REPO}/shared/SmartMixerUi/src)
target_compile_options(phone_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME phone_catalog COMMAND phone_tests)
add_executable(rgb_sync_tests test_rgb_sync.cpp)
target_include_directories(rgb_sync_tests PRIVATE ${REPO}/display_controller/src)
target_compile_options(rgb_sync_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME rgb_frame_sync COMMAND rgb_sync_tests)
add_executable(rgb_gate_tests test_rgb_gate.cpp)
target_include_directories(rgb_gate_tests PRIVATE ${REPO}/display_controller/src)
target_compile_options(rgb_gate_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(rgb_gate_tests PRIVATE lvgl)
add_test(NAME rgb_refresh_gate COMMAND rgb_gate_tests)
add_executable(recipe_glass_tests test_recipe_glass.cpp)
target_include_directories(recipe_glass_tests PRIVATE ${REPO}/shared/SmartMixerUi/src)
target_compile_options(recipe_glass_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME recipe_glass COMMAND recipe_glass_tests)
