# Bruce simulator: the firmware UI of the Waveshare ESP32-S3-Touch-AMOLED-2.06
# port, compiled for the host and shown in an SDL2 window.
#
#   cmake -S simulator -B simulator/build && cmake --build simulator/build -j
#   simulator/build/bruce-sim --data simulator/data
#   Sanitizers: add -DBRUCE_SIM_SANITIZE=address,undefined (see below)
cmake_minimum_required(VERSION 3.16)
project(bruce-sim LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)   # the firmware is built as gnu++2b by arduino-esp32
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Sanitizer build, e.g. -DBRUCE_SIM_SANITIZE=address,undefined into its own build dir:
#   cmake -S simulator -B simulator/build-asan -DBRUCE_SIM_SANITIZE=address,undefined
# UBSan aborts on the first report so a test run fails instead of logging and carrying on.
set(BRUCE_SIM_SANITIZE "" CACHE STRING "Sanitizers for the simulator (e.g. address,undefined)")
if(BRUCE_SIM_SANITIZE)
  add_compile_options(-fsanitize=${BRUCE_SIM_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${BRUCE_SIM_SANITIZE})
endif()

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/..)   # firmware repository root
set(SIM ${CMAKE_CURRENT_SOURCE_DIR})

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)

# ---- third-party libraries, same ones the firmware build pulls in ----------
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
function(sim_fetch name repo tag)
  FetchContent_Declare(${name} GIT_REPOSITORY ${repo} GIT_TAG ${tag} GIT_SHALLOW ON
                       SOURCE_SUBDIR _none_)  # sources only, never their CMake
  FetchContent_MakeAvailable(${name})
  set(${name}_DIR_ ${${name}_SOURCE_DIR} PARENT_SCOPE)
endfunction()
sim_fetch(arduino_gfx https://github.com/moononournation/Arduino_GFX.git v1.7.0)
sim_fetch(arduinojson https://github.com/bblanchon/ArduinoJson.git v7.4.3)
sim_fetch(simplecli   https://github.com/rennancockles/SimpleCLI.git b23d377935c80cc5a9214bcf24e1f1cf68debc6a)
sim_fetch(esp32time   https://github.com/fbiego/ESP32Time.git 2.0.6)
sim_fetch(jpegdecoder https://github.com/Bodmer/JPEGDecoder.git 2.0.0)
sim_fetch(pngdec      https://github.com/bitbank2/PNGdec.git 1.1.7)
sim_fetch(animatedgif https://github.com/bitbank2/AnimatedGIF.git 2.2.0)

# ---- generated headers ------------------------------------------------------
string(TIMESTAMP SIM_YEAR "%Y")
file(WRITE ${CMAKE_BINARY_DIR}/generated/current_year.h "#pragma once\n#define CURRENT_YEAR ${SIM_YEAR}\n")

# ---- build flags of [env:waveshare-amoled-2-06] ----------------------------
set(BOARD_DEFS
  BRUCE_SIMULATOR=1
  # [env] of platformio.ini
  BRUCE_VERSION="dev-sim" GIT_COMMIT_HASH="simulator" EEPROMSIZE=128 LH=8 LW=6
  ENABLE_RAM_LOGGING=1 BRUCE_NO_IQ_RECORD=1
  # boards/waveshare-amoled-2-06/waveshare-amoled-2-06.ini
  CORE_DEBUG_LEVEL=1 ARDUINO_USB_CDC_ON_BOOT=1 ARDUINO_USB_MODE=1 BOARD_HAS_PSRAM=1
  HAS_TOUCH=1 HAS_TOUCH_GESTURES=1 HAS_1_BUTTON=1
  TFT_DATABUS_N=1 TFT_DISPLAY_DRIVER_N=41 USE_CANVAS=1 CANVAS_FLUSH_TASK=1
  TFT_WIDTH=410 TFT_HEIGHT=502
  TFT_CS=12 TFT_RST=8 TFT_SCLK=11 TFT_D0=4 TFT_D1=5 TFT_D2=6 TFT_D3=7 TFT_IPS=0
  TFT_COL_OFS1=22 TFT_ROW_OFS1=0 TFT_COL_OFS2=0 TFT_ROW_OFS2=0
  DEVICE_NAME="Waveshare AMOLED 2.06" BTN_ALIAS="BOOT"
  ROTATION=0 DEFAULT_COLOR_INVERTED=0 LOCK_COLOR_INVERTED=1
  HAS_WATCH_HOME=1 HAS_WATCH_KEYBOARD=1 SWIPE_RIGHT_IS_BACK=1 DEFAULT_MAIN_MENU_STYLE=1 HIDE_TOUCH_FOOTER=1
  FP=3 FM=4 FG=5 TOUCH_MENU_ROW_H=84 MENU_ROW_RADIUS=24 GRID_MIN_CELL_W=110 GRID_MIN_CELL_H=125
  HIDE_BORDER=1 BORDER_OFFSET_FROM_SCREEN_EDGE=14 STATUS_BAR_INSET_X=30 TOUCH_FOOTER_HEIGHT=40
  KEYBOARD_INSET_X=24 KEYBOARD_INSET_TOP=30
  "IR_TX_PINS={{\"Unavailable\", -1}}" "IR_RX_PINS={{\"Unavailable\", -1}}"
  "RF_TX_PINS={{\"Unavailable\", -1}}" "RF_RX_PINS={{\"Unavailable\", -1}}"
  DEEPSLEEP_WAKEUP_PIN=0 DEEPSLEEP_PIN_ACT=LOW
)

set(SHIM_INCLUDES
  ${SIM}/shim/core
  ${SIM}/shim/vendor/arduino-esp32
  ${SIM}/shim/net
  ${SIM}/shim/libs
  ${SIM}/host
  ${CMAKE_BINARY_DIR}/generated
)
set(FW_INCLUDES
  ${FW}/boards/waveshare-amoled-2-06
  ${FW}/src
  ${FW}/include
  ${FW}/lib/HAL
  ${FW}/lib/DisplayDrivers/src
  ${FW}/lib/RTC
  ${FW}/lib/utility
  ${FW}/lib/Bad_Usb_Lib
  ${FW}/lib/PN532_SRIX
  ${FW}/lib/TFT_eSPI_QRcode
)
set(DEP_INCLUDES
  ${arduino_gfx_DIR_}/src
  ${arduinojson_DIR_}/src
  ${simplecli_DIR_}/src
  ${esp32time_DIR_}
  ${jpegdecoder_DIR_}/src
  ${pngdec_DIR_}/src
  ${animatedgif_DIR_}/src
)

# ---- Arduino core + third-party libraries ----------------------------------
set(V ${SIM}/shim/vendor/arduino-esp32)
set(GFX ${arduino_gfx_DIR_}/src)
file(GLOB GFX_FONTS ${GFX}/font/*.c)
add_library(simlibs STATIC
  ${V}/WString.cpp ${V}/Print.cpp ${V}/Stream.cpp ${V}/StreamString.cpp ${V}/stdlib_noniso.c
  ${V}/FS.cpp ${V}/vfs_api.cpp
  ${GFX}/Arduino_DataBus.cpp ${GFX}/Arduino_G.cpp ${GFX}/Arduino_GFX.cpp ${GFX}/Arduino_TFT.cpp
  ${GFX}/Arduino_OLED.cpp ${GFX}/canvas/Arduino_Canvas.cpp ${GFX}/display/Arduino_CO5300.cpp ${GFX_FONTS}
  ${simplecli_DIR_}/src/SimpleCLI.cpp ${simplecli_DIR_}/src/Argument.cpp ${simplecli_DIR_}/src/Command.cpp
  ${simplecli_DIR_}/src/CommandError.cpp
  ${esp32time_DIR_}/ESP32Time.cpp
  ${jpegdecoder_DIR_}/src/JPEGDecoder.cpp ${jpegdecoder_DIR_}/src/picojpeg.c
  ${pngdec_DIR_}/src/PNGdec.cpp
  ${animatedgif_DIR_}/src/AnimatedGIF.cpp
)
file(GLOB SIMPLECLI_C ${simplecli_DIR_}/src/c/*.c)
file(GLOB PNGDEC_ZLIB ${pngdec_DIR_}/src/*.c)   # PNGdec ships its own inflate
target_sources(simlibs PRIVATE ${SIMPLECLI_C} ${PNGDEC_ZLIB})
target_include_directories(simlibs PUBLIC ${SHIM_INCLUDES} ${FW}/boards/waveshare-amoled-2-06 ${DEP_INCLUDES})
target_compile_definitions(simlibs PUBLIC ${BOARD_DEFS})
target_compile_options(simlibs PRIVATE -w)

# ---- firmware sources compiled unmodified ----------------------------------
set(FW_SOURCES
  ${FW}/src/main.cpp
  ${FW}/boards/waveshare-amoled-2-06/interface.cpp
  ${FW}/lib/DisplayDrivers/src/backends/ardgfx.cpp
  ${FW}/lib/DisplayDrivers/src/DisplayConfig.cpp
  ${FW}/src/hal/inputs/buttons.cpp
  ${FW}/src/hal/inputs/touch.cpp
  ${FW}/src/hal/inputs/gesture.cpp
  ${FW}/src/hal/display/canvas_flush.cpp
  ${FW}/src/hal/power/gauge.cpp
  ${FW}/src/hal/power/pmic.cpp
  ${FW}/src/hal/bright/bright.cpp
  ${FW}/src/core/epaper.cpp
  ${FW}/src/core/display.cpp
  ${FW}/src/core/mykeyboard.cpp
  ${FW}/src/core/main_menu.cpp
  ${FW}/src/core/watch_home.cpp
  ${FW}/src/core/watch_keyboard.cpp
  ${FW}/src/core/busy.cpp
  ${FW}/src/core/theme.cpp
  ${FW}/src/core/config.cpp
  ${FW}/src/core/configPins.cpp
  ${FW}/src/core/settings.cpp
  ${FW}/src/core/utils.cpp
  ${FW}/src/core/scrollableTextArea.cpp
  ${FW}/src/core/sd_functions.cpp
  ${FW}/src/core/powerSave.cpp
  ${FW}/src/core/startup_app.cpp
  ${FW}/src/core/passwords.cpp
  ${FW}/src/core/type_convertion.cpp
  ${FW}/src/core/ram_profile.cpp
  ${FW}/src/core/bus_HAL.cpp
  ${FW}/src/core/led_control.cpp
  ${FW}/src/core/tftLogger/tftLogger.cpp
  ${FW}/src/core/mifare_keys_manager.cpp
  ${FW}/src/core/i2c_finder.cpp
  # modules that are pure UI or only need the stubbed BLE types
  ${FW}/src/modules/others/timer.cpp
  ${FW}/src/modules/others/clock_apps.cpp
  ${FW}/src/modules/others/qrcode_menu.cpp
  ${FW}/lib/TFT_eSPI_QRcode/src/qrcode.cpp
  ${FW}/lib/TFT_eSPI_QRcode/src/qrencode.c
  ${FW}/lib/TFT_eSPI_QRcode/src/frame.c
  ${FW}/src/modules/ble_api/ble_api.cpp
  ${FW}/src/modules/ble_api/services/BLESerialService.cpp
  ${FW}/src/modules/ble_api/services/BatteryService.cpp
)
file(GLOB FW_MENUS CONFIGURE_DEPENDS ${FW}/src/core/menu_items/*.cpp)
list(APPEND FW_SOURCES ${FW_MENUS})

file(GLOB HOST_SOURCES CONFIGURE_DEPENDS ${SIM}/host/*.cpp)
file(GLOB STUB_SOURCES CONFIGURE_DEPENDS ${SIM}/stubs/*.cpp)

add_executable(bruce-sim ${FW_SOURCES} ${HOST_SOURCES} ${STUB_SOURCES})
target_include_directories(bruce-sim PRIVATE ${SHIM_INCLUDES} ${FW_INCLUDES} ${DEP_INCLUDES} ${SDL2_INCLUDE_DIRS})
target_compile_options(bruce-sim PRIVATE -Wno-narrowing -Wno-unused-variable -Wno-deprecated-declarations
  -Wno-c++11-narrowing -Wno-macro-redefined -Wno-switch -Wno-unused-value -Wno-format -Wno-parentheses
  -Wno-pragma-pack -Wno-return-type-c-linkage -Wno-inconsistent-missing-override -Wno-deprecated-volatile)
# The firmware's display backend gets the simulated bus instead of the ESP32 one.
set_source_files_properties(${FW}/lib/DisplayDrivers/src/backends/ardgfx.cpp PROPERTIES
  COMPILE_OPTIONS "-include;${SIM}/host/Arduino_ESP32QSPI.h")
set_source_files_properties(${FW}/src/core/menu_items/RFIDMenu.cpp PROPERTIES
  COMPILE_OPTIONS "-include;${SIM}/host/compat_rfidmenu.h")
target_link_libraries(bruce-sim PRIVATE simlibs Threads::Threads)
if(TARGET SDL2::SDL2)
  target_link_libraries(bruce-sim PRIVATE SDL2::SDL2)
else()
  target_link_libraries(bruce-sim PRIVATE ${SDL2_LIBRARIES})
endif()
