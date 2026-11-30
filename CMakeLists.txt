cmake_minimum_required(VERSION 3.22)
project(SimpleCompressor VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SimpleCompressor
    PRODUCT_NAME "Simple Compressor"
    COMPANY_NAME "MyPlugins"
    PLUGIN_MANUFACTURER_CODE Mypl
    PLUGIN_CODE Scmp
    FORMATS VST3
    IS_SYNTH FALSE
    VST3_CATEGORIES Fx Dynamics)

target_sources(SimpleCompressor PRIVATE PluginProcessor.cpp)

target_compile_definitions(SimpleCompressor PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SimpleCompressor
    PRIVATE juce::juce_audio_processors
    PUBLIC  juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
