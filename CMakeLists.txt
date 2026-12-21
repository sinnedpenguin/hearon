cmake_minimum_required(VERSION 3.22)
project(HearOn VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static MSVC runtime: the .vst3 needs no VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
# Nayuki QR Code generator (MIT). No CMakeLists upstream; we just compile its .cpp.
FetchContent_Declare(qrcodegen
    GIT_REPOSITORY https://github.com/nayuki/QR-Code-generator.git
    GIT_TAG v1.8.0
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE qrcodegen)

juce_add_plugin(HearOn
    COMPANY_NAME "sinnedpenguin"
    PRODUCT_NAME "HearOn"
    PLUGIN_MANUFACTURER_CODE Lcto
    PLUGIN_CODE HrOn
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Fx Analyzer
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_COPY_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3")

# The version lives only in project(... VERSION ...) above, and the copyright
# year is the year of the build. Both files below are generated from them at
# configure time, so nothing needs bumping by hand.
set(HO_VERSION ${PROJECT_VERSION})
string(TIMESTAMP HO_YEAR "%Y" UTC)   # copyright year = year of the build
configure_file(Source/Version.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/Version.hpp @ONLY)
configure_file(web/index.html ${CMAKE_CURRENT_BINARY_DIR}/generated/web/index.html @ONLY)

# The generated index.html (version filled in) is embedded into the plugin
# (BinaryData::index_html).
juce_add_binary_data(HoWebData SOURCES ${CMAKE_CURRENT_BINARY_DIR}/generated/web/index.html)

target_sources(HearOn PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/StreamServer.cpp
    ${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp)

target_include_directories(HearOn PRIVATE Source ${CMAKE_CURRENT_BINARY_DIR}/generated ${qrcodegen_SOURCE_DIR}/cpp)

target_compile_definitions(HearOn PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(HearOn
    PRIVATE
        HoWebData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
