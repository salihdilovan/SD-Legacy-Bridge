cmake_minimum_required(VERSION 3.15)
project(SD_Legacy_Synth_Bridge VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
set(SD_JUCE_DIR "D:/Plugins/build/juce-src" CACHE PATH "Local JUCE source folder")
if(EXISTS "${SD_JUCE_DIR}/CMakeLists.txt" AND EXISTS "${SD_JUCE_DIR}/modules")
    message(STATUS "JUCE: using the local copy in ${SD_JUCE_DIR} (no download)")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${SD_JUCE_DIR}" CACHE PATH "" FORCE)
else()
    message(STATUS "JUCE: local copy not found in ${SD_JUCE_DIR}, downloading JUCE")
endif()
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SD_Legacy_Synth_Bridge
    COMPANY_NAME "Salih Dilovan"
    BUNDLE_ID "com.salihdilovan.sdlegacysynthbridge"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Sdil
    PLUGIN_CODE Sdls
    FORMATS VST3
    PRODUCT_NAME "SD Legacy Synth Bridge"
)

juce_generate_juce_header(SD_Legacy_Synth_Bridge)

target_sources(SD_Legacy_Synth_Bridge PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
)

target_compile_definitions(SD_Legacy_Synth_Bridge PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_VST3=0
)

target_link_libraries(SD_Legacy_Synth_Bridge PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_basics
)



