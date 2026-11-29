cmake_minimum_required(VERSION 3.25)
project(SpudMix VERSION 0.8.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# The source tree lives in a Google Drive-synced folder. Building inside it
# would sync megabytes of build output to the cloud, so refuse in-source builds.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Build out of tree, e.g. scripts/build.sh (uses ~/.cache/spudmix-build)")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3>=1.0)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)

add_compile_definitions(SPUDMIX_VERSION="${PROJECT_VERSION}")
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

find_package(nlohmann_json 3.10 REQUIRED)

# Effects (pure DSP; RNNoise is loaded at runtime with dlopen, so no link dependency).
add_library(spudmix_effects STATIC src/effects/ChannelFx.cpp src/effects/Denoiser.cpp)
target_include_directories(spudmix_effects PUBLIC src)
target_link_libraries(spudmix_effects PUBLIC ${CMAKE_DL_LIBS})

# Pure DSP/mixing core: no PipeWire, unit-testable.
add_library(spudmix_core STATIC src/audio/MixerCore.cpp)
target_include_directories(spudmix_core PUBLIC src)
target_link_libraries(spudmix_core PUBLIC spudmix_effects)

# Control protocol (pure, no sockets).
add_library(spudmix_api STATIC src/api/CommandHandler.cpp src/api/Script.cpp
  src/configuration/SettingsStore.cpp src/configuration/Profiles.cpp src/macros/Macros.cpp)
target_link_libraries(spudmix_api PUBLIC spudmix_core nlohmann_json::nlohmann_json)

# PipeWire integration.
add_library(spudmix_pw STATIC
  src/audio/EngineNode.cpp
  src/devices/GraphRegistry.cpp
  src/routing/LinkManager.cpp
  src/routing/AppPlacement.cpp
  src/routing/EngineRouting.cpp
  src/network/VbanPacket.cpp
  src/network/Vban.cpp
  src/midi/Midi.cpp
  src/routing/VirtualDevice.cpp)
target_link_libraries(spudmix_pw PUBLIC spudmix_core spudmix_api PkgConfig::PIPEWIRE PkgConfig::ALSA)
# PipeWire's C headers trigger some C++-only warnings that are not ours to fix.
target_compile_options(spudmix_pw PRIVATE -Wno-pedantic -Wno-missing-field-initializers)

add_executable(spudmix-engine src/main.cpp)
target_sources(spudmix_api PRIVATE src/api/ControlServer.cpp src/api/RemoteApi.cpp)
target_link_libraries(spudmix_api PUBLIC PkgConfig::PIPEWIRE)
target_compile_options(spudmix_api PRIVATE -Wno-pedantic -Wno-missing-field-initializers)
target_link_libraries(spudmix-engine PRIVATE spudmix_pw spudmix_api)
target_compile_options(spudmix-engine PRIVATE -Wno-pedantic -Wno-missing-field-initializers)

include(CTest)
if(BUILD_TESTING)
  add_executable(test_mixer_core tests/test_mixer_core.cpp)
  target_link_libraries(test_mixer_core PRIVATE spudmix_pw)
  target_compile_options(test_mixer_core PRIVATE -Wno-pedantic)
  add_test(NAME mixer_core COMMAND test_mixer_core)
  add_executable(test_command_handler tests/test_command_handler.cpp)
  target_link_libraries(test_command_handler PRIVATE spudmix_api)
  add_test(NAME command_handler COMMAND test_command_handler)
  add_executable(test_effects tests/test_effects.cpp)
  target_link_libraries(test_effects PRIVATE spudmix_effects)
  add_test(NAME effects COMMAND test_effects)
  add_executable(test_script tests/test_script.cpp)
  target_link_libraries(test_script PRIVATE spudmix_api)
  add_test(NAME script COMMAND test_script)
  add_executable(test_macros tests/test_macros.cpp)
  target_link_libraries(test_macros PRIVATE spudmix_api)
  add_test(NAME macros COMMAND test_macros)
  add_executable(test_vban tests/test_vban.cpp src/network/VbanPacket.cpp)
  target_include_directories(test_vban PRIVATE src)
  add_test(NAME vban COMMAND test_vban)
  add_executable(test_midi tests/test_midi.cpp)
  target_link_libraries(test_midi PRIVATE spudmix_pw)
  target_compile_options(test_midi PRIVATE -Wno-pedantic)
  add_test(NAME midi COMMAND test_midi)
  add_executable(test_profiles tests/test_profiles.cpp)
  target_link_libraries(test_profiles PRIVATE spudmix_api)
  add_test(NAME profiles COMMAND test_profiles)
  add_executable(test_app_placement tests/test_app_placement.cpp)
  target_link_libraries(test_app_placement PRIVATE spudmix_pw)
  target_compile_options(test_app_placement PRIVATE -Wno-pedantic)
  add_test(NAME app_placement COMMAND test_app_placement)
  # Live helper for tests/integration/app_placement_test.py: runs AppPlacement
  # with a test prefix, so it never touches the real SpudMix devices.
  add_executable(app_placement_probe tests/integration/app_placement_probe.cpp)
  target_link_libraries(app_placement_probe PRIVATE spudmix_pw)
  target_compile_options(app_placement_probe PRIVATE -Wno-pedantic)
endif()

install(TARGETS spudmix-engine RUNTIME DESTINATION bin)

# ---- GUI (Qt 6 / QML) ----
option(SPUDMIX_BUILD_GUI "Build the Qt 6 mixer window" ON)
if(SPUDMIX_BUILD_GUI)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 Network DBus)
  qt_standard_project_setup(REQUIRES 6.5)
  qt_policy(SET QTP0004 NEW)  # generate qmldir for the qml/ subfolder
  qt_add_executable(spudmix src/gui/main.cpp src/gui/EngineClient.cpp src/gui/EngineClient.hpp
    src/gui/Hotkeys.cpp src/gui/Hotkeys.hpp src/gui/Autostart.cpp src/gui/Autostart.hpp)
  set_source_files_properties(src/gui/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
  qt_add_qml_module(spudmix
    URI SpudMix
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
      src/gui/qml/Main.qml
      src/gui/qml/ChannelStrip.qml
      src/gui/qml/LevelMeter.qml
      src/gui/qml/MixButton.qml
      src/gui/qml/DevicePicker.qml
      src/gui/qml/FxPanel.qml
      src/gui/qml/MacroBar.qml
      src/gui/qml/MacroEditor.qml
      src/gui/qml/SettingsDialog.qml
      src/gui/qml/Theme.qml)
  qt_add_resources(spudmix "icons" PREFIX "/icons" BASE resources FILES resources/spudmix.svg)
  target_include_directories(spudmix PRIVATE src/gui)
  target_link_libraries(spudmix PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::DBus)
  # Qt's own headers trip -Wconversion; keep it for our engine code only.
  target_compile_options(spudmix PRIVATE -Wno-conversion -Wno-shadow)
  install(TARGETS spudmix RUNTIME DESTINATION bin)

  # Window tests: the real QML driven with simulated mouse input against a fake
  # engine (tests/qml). Skipped when qmltestrunner is not installed.
  if(BUILD_TESTING)
    # Start-at-login file handling (needs only Qt Core/Qml, no window).
    add_executable(test_autostart tests/test_autostart.cpp src/gui/Autostart.cpp src/gui/Autostart.hpp)
    set_target_properties(test_autostart PROPERTIES AUTOMOC ON)
    target_include_directories(test_autostart PRIVATE src/gui)
    target_link_libraries(test_autostart PRIVATE Qt6::Core Qt6::Qml)
    target_compile_options(test_autostart PRIVATE -Wno-conversion -Wno-shadow)
    add_test(NAME autostart COMMAND test_autostart)
    find_program(QMLTESTRUNNER NAMES qmltestrunner qmltestrunner6
                 HINTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}" /usr/lib64/qt6/bin /usr/lib/qt6/bin)
    if(QMLTESTRUNNER)
      add_test(NAME gui_window COMMAND "${CMAKE_SOURCE_DIR}/tests/qml/run.sh" "${QMLTESTRUNNER}")
    else()
      message(STATUS "qmltestrunner not found: GUI window tests skipped")
    endif()
  endif()
endif()
