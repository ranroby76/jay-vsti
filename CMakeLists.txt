# D:\workspace\SONIFY PLUGINS jay\CMakeLists.txt
#
# Jay - Fanan's capture sampler.  JUCE 9.0.5: VST3 and CLAP on Windows (x64 and ARM64), macOS and
# Linux, and AU on macOS. JUCE 9 builds no CLAP of its own: CLAP comes from clap-juce-extensions.
# Hosts up to 8 VSTi plugins (loaded straight from their files, no scanning),
# renders every unmuted slot together into one multisampled instrument, and
# plays it with the SFZ player's engine.
#
# The root path contains spaces, so keep every path quoted:
#     cd "D:\workspace\SONIFY PLUGINS jay"
#     cmake -B build -G "Visual Studio 18 2026" -A x64
#     cmake --build build --config Release --target Jay_VST3 Jay_CLAP
#
# Windows on ARM (built on this PC, for ARM PCs):
#     cmake -B build-arm64 -G "Visual Studio 18 2026" -A ARM64
#     cmake --build build-arm64 --config Release --target Jay_VST3 Jay_CLAP
#
# The plugins land in build\Jay_artefacts\Release\VST3\Jay.vst3 and ...\CLAP\Jay.clap - nothing is
# copied anywhere else. The Windows installer (wix\Jay.wixproj) installs them; macOS and Linux are
# built on GitHub Actions (.github/workflows).
#
# Loading plugins: VST3 always; VST 2 when the VST 2 SDK is found at
# JAY_VST2_SDK_PATH (it must hold pluginterfaces\vst2.x\aeffect.h).

cmake_minimum_required(VERSION 3.22)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/Version.h" _jay_ver REGEX "^#define JAY_VERSION[ \t]+\"")
string(REGEX REPLACE ".*\"([0-9]+\\.[0-9]+\\.[0-9]+)\".*" "\\1" JAY_VERSION "${_jay_ver}")

project(Jay VERSION ${JAY_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
    enable_language(OBJC OBJCXX)
    # One universal build (Apple Silicon and Intel) unless the command line says otherwise.
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "" FORCE)
    endif()
endif()

# ---- JUCE 9.0.5 ----------------------------------------------------------------
# -DJUCE_DIR (or the older -DJAY_JUCE_PATH) wins; else libs/JUCE (where the GitHub workflows clone it);
# else the development machine's D:/workspace/JUCE.
if(NOT JUCE_DIR AND JAY_JUCE_PATH)
    set(JUCE_DIR "${JAY_JUCE_PATH}")
endif()
if(NOT JUCE_DIR)
    foreach(_juce "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE" "D:/workspace/JUCE")
        if(EXISTS "${_juce}/CMakeLists.txt")
            set(JUCE_DIR "${_juce}" CACHE PATH "JUCE 9 folder")
            break()
        endif()
    endforeach()
endif()
if(NOT JUCE_DIR OR NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found: pass -DJUCE_DIR=<your JUCE 9.0.5 folder>, or put it in ${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")
endif()
add_subdirectory("${JUCE_DIR}" JUCE)

# ---- clap-juce-extensions ------------------------------------------------------------
# -DCLAP_EXTENSIONS_DIR wins; else D:/workspace/clap-juce-extensions-main (this PC); else
# libs/CLAP_Extensions (the workflows' clone, with its clap and clap-helpers submodules).
if(NOT CLAP_EXTENSIONS_DIR)
    foreach(_clap "D:/workspace/clap-juce-extensions-main" "${CMAKE_CURRENT_SOURCE_DIR}/libs/CLAP_Extensions")
        if(EXISTS "${_clap}/CMakeLists.txt")
            set(CLAP_EXTENSIONS_DIR "${_clap}" CACHE PATH "clap-juce-extensions folder")
            break()
        endif()
    endforeach()
endif()
if(NOT CLAP_EXTENSIONS_DIR OR NOT EXISTS "${CLAP_EXTENSIONS_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "clap-juce-extensions not found: pass -DCLAP_EXTENSIONS_DIR=<its folder>, or clone it "
                        "(git clone --recursive https://github.com/free-audio/clap-juce-extensions.git libs/CLAP_Extensions)")
endif()
add_subdirectory("${CLAP_EXTENSIONS_DIR}" clap-juce-extensions EXCLUDE_FROM_ALL)
set(JAY_CLAP_INCLUDE "${CLAP_EXTENSIONS_DIR}/clap-libs/clap/include")

# ---- The VST 2 SDK (loading VST 2 plugins) -------------------------------------
set(JAY_VST2_SDK_PATH "D:/workspace/vst2sdk" CACHE PATH "VST 2 SDK folder (holds pluginterfaces/vst2.x)")
if(EXISTS "${JAY_VST2_SDK_PATH}/pluginterfaces/vst2.x/aeffect.h")
    set(JAY_HOST_VST2 1)
    message(STATUS "Jay: loading VST 2 plugins (SDK at ${JAY_VST2_SDK_PATH})")
else()
    set(JAY_HOST_VST2 0)
    message(WARNING "Jay: no VST 2 SDK at ${JAY_VST2_SDK_PATH} - VST 2 plugins won't load")
endif()

# ---- The plugin --------------------------------------------------------------
set(JAY_FORMATS VST3)
if(APPLE)
    list(APPEND JAY_FORMATS AU)
endif()

juce_add_plugin(Jay
    COMPANY_NAME                "Fanan"
    COMPANY_WEBSITE             "https://fanan.com"
    BUNDLE_ID                   "com.fanan.jay"
    PLUGIN_MANUFACTURER_CODE    Fnan
    PLUGIN_CODE                 Jayy
    PRODUCT_NAME                "Jay"
    DESCRIPTION                 "Capture sampler"
    VERSION                     "${JAY_VERSION}"
    FORMATS                     ${JAY_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Sampler
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice)

juce_generate_juce_header(Jay)

juce_add_binary_data(JayAssets SOURCES assets/fanan_logo.png assets/jay.png
    assets/fonts/Barlow_Condensed-Bold.ttf assets/fonts/Barlow_Condensed-Regular.ttf assets/fonts/Share_Tech_Mono-Regular.ttf)

target_sources(Jay PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/SamplerEngine.cpp
    src/Instrument.cpp
    src/HostSlots.cpp
    src/CaptureEngine.cpp
    src/CaptureTab.cpp
    src/SamplingKeyboard.cpp
    src/Manual.cpp
    src/CaymanLook.cpp
    src/PlayTab.cpp
    src/BlobWriter.cpp
    src/MidiLink.cpp
    src/MidiLinkUi.cpp
    src/Registration.cpp)

target_include_directories(Jay PRIVATE src)

target_compile_definitions(Jay PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_FLAC=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=${JAY_HOST_VST2})

if(JAY_HOST_VST2)
    target_include_directories(Jay PRIVATE "${JAY_VST2_SDK_PATH}")
endif()

if(WIN32)
    target_compile_definitions(Jay PUBLIC JUCE_WIN_PER_MONITOR_DPI_AWARE=1 _CRT_SECURE_NO_WARNINGS)
endif()

if(APPLE)
    target_compile_definitions(Jay PUBLIC JUCE_PLUGINHOST_AU=1)
endif()

if(MSVC)
    target_compile_options(Jay PRIVATE /utf-8 /bigobj)
endif()

target_link_libraries(Jay
    PRIVATE
        JayAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

clap_juce_extensions_plugin(TARGET Jay
    CLAP_ID       "com.fanan.jay"
    CLAP_FEATURES instrument sampler stereo)

set_target_properties(JayAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- Smoke tests (console, not shipped): cmake -DJAY_BUILD_TESTS=ON ----------
option(JAY_BUILD_TESTS "Build the JayTests console app" OFF)
if(JAY_BUILD_TESTS)
    juce_add_console_app(JayTests PRODUCT_NAME "JayTests")
    juce_generate_juce_header(JayTests)
    target_sources(JayTests PRIVATE
        tests/JayTests.cpp
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/SamplerEngine.cpp
        src/Instrument.cpp
        src/HostSlots.cpp
        src/CaptureEngine.cpp
        src/CaptureTab.cpp
        src/SamplingKeyboard.cpp
        src/Manual.cpp
        src/CaymanLook.cpp
        src/PlayTab.cpp
        src/BlobWriter.cpp
        src/MidiLink.cpp
        src/MidiLinkUi.cpp
        src/Registration.cpp)
    target_include_directories(JayTests PRIVATE src)
    target_include_directories(JayTests SYSTEM PRIVATE "${JAY_CLAP_INCLUDE}")   # the CLAP smoke test loads Jay.clap
    target_compile_definitions(JayTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1 JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_VST=${JAY_HOST_VST2}
        JUCE_STANDALONE_APPLICATION=1)
    if(JAY_HOST_VST2)
        target_include_directories(JayTests PRIVATE "${JAY_VST2_SDK_PATH}")
    endif()
    if(MSVC)
        target_compile_options(JayTests PRIVATE /utf-8 /bigobj)
    endif()
    target_link_libraries(JayTests PRIVATE
        JayAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_gui_extra
        juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
