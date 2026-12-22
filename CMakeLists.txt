cmake_minimum_required(VERSION 3.22)

project(LZDefeedback VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

option(LZDF_BUILD_PLUGIN "Build the JUCE plugin" ON)
option(LZDF_BUILD_RACK "Build the standalone rack app" ON)

# DSP core simulation tests (no JUCE)
enable_testing()
add_executable(sim_test tests/sim_test.cpp)
target_include_directories(sim_test PRIVATE src)
add_test(NAME sim_test COMMAND sim_test)

# Rack core tests (no JUCE either): chain, levels, snapshots, MIDI/OSC, document
add_executable(rack_test tests/rack_test.cpp)
target_include_directories(rack_test PRIVATE src)
add_test(NAME rack_test COMMAND rack_test)

if(LZDF_BUILD_PLUGIN)
    add_subdirectory(external/JUCE)

    juce_add_plugin(LZDefeedback
        COMPANY_NAME "Lars Zumpe Medienproduktion"
        BUNDLE_ID "de.zumpelars.lzdefeedback"
        PLUGIN_MANUFACTURER_CODE Lzmp
        PLUGIN_CODE Lzdf
        PRODUCT_NAME "LZ Defeedback"
        FORMATS VST3 AU Standalone
        # Ohne diesen Text beendet macOS die Standalone-App beim ersten Zugriff auf den Eingang.
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "LZ Defeedback braucht das Mikrofon bzw. den Eingang des Audiointerfaces."
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Tools
        AU_MAIN_TYPE kAudioUnitType_Effect)

    target_sources(LZDefeedback PRIVATE
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.cpp)

    target_include_directories(LZDefeedback PRIVATE src)

    target_compile_definitions(LZDefeedback PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(LZDefeedback
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

if(LZDF_BUILD_PLUGIN AND LZDF_BUILD_RACK)
    # Standalone rack: one chain per channel, snapshots, MIDI/OSC
    juce_add_gui_app(LZDefeedbackRack
        COMPANY_NAME "Lars Zumpe Medienproduktion"
        BUNDLE_ID "de.zumpelars.lzdefeedbackrack"
        PRODUCT_NAME "LZ Defeedback Rack"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "LZ Defeedback Rack braucht das Mikrofon bzw. den Eingang des Audiointerfaces."
        DOCUMENT_EXTENSIONS lzrack)

    target_sources(LZDefeedbackRack PRIVATE src/app/Main.cpp)

    target_include_directories(LZDefeedbackRack PRIVATE src)

    target_compile_definitions(LZDefeedbackRack PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=1
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_PLUGINHOST_LV2=0
        JUCE_APPLICATION_NAME_STRING="LZ Defeedback Rack"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

    target_link_libraries(LZDefeedbackRack
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_osc
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
