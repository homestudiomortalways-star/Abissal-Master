cmake_minimum_required(VERSION 3.22)
project(AbissalMaster VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# JUCE: usa -DJUCE_DIR=caminho se ja tiver; senao baixa sozinho
if(JUCE_DIR)
  add_subdirectory(${JUCE_DIR} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                       GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(AbissalMaster
  COMPANY_NAME "Abissal"
  PLUGIN_MANUFACTURER_CODE Abis
  PLUGIN_CODE AbMs
  FORMATS VST3 Standalone
  PRODUCT_NAME "Abissal Master"
  VST3_CATEGORIES Fx Mastering)

target_sources(AbissalMaster PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(AbissalMaster PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
if(MSVC)
  target_compile_options(AbissalMaster PUBLIC /utf-8)
endif()
target_link_libraries(AbissalMaster
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

option(ABISSAL_TESTS "Compila o teste de audio" OFF)
if(ABISSAL_TESTS)
  juce_add_console_app(AbissalTest)
  target_sources(AbissalTest PRIVATE test/test.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  target_compile_definitions(AbissalTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="Abissal Master")
  target_link_libraries(AbissalTest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
