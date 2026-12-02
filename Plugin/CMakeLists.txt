cmake_minimum_required(VERSION 3.22)
project(SwellSplit VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(../ThirdParty/JUCE "${CMAKE_BINARY_DIR}/JUCE")
add_subdirectory(../Engine "${CMAKE_BINARY_DIR}/Engine")

set(SWELL_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND SWELL_FORMATS AU)
endif()

juce_add_plugin(SwellSplit
    PRODUCT_NAME "Swell Split"
    COMPANY_NAME "Swell Audio"
    BUNDLE_ID "com.swellaudio.swellsplit"
    PLUGIN_MANUFACTURER_CODE Swel
    PLUGIN_CODE SwSp
    FORMATS ${SWELL_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Restoration
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(SwellSplit PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(SwellSplit PRIVATE Source)

juce_add_binary_data(SwellSplitAssets SOURCES Resources/swell-mark.png)

target_compile_definitions(SwellSplit PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SwellSplit
    PRIVATE swell_engine SwellSplitAssets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

set(SWELL_MODELS "${CMAKE_CURRENT_SOURCE_DIR}/../Engine/models")
set(SWELL_ORT "${CMAKE_CURRENT_SOURCE_DIR}/../ThirdParty/onnxruntime/lib")

if(WIN32)
    # onnxruntime.dll sits next to the plugin binary and is loaded by full path at first use
    # (a host never searches the plugin's folder, and Windows ships another onnxruntime.dll).
    target_link_options(SwellSplit INTERFACE "/DELAYLOAD:onnxruntime.dll")
    target_link_libraries(SwellSplit INTERFACE delayimp)
endif()

# Models shipped with the plugin: the 8-bit one is in the repository, the 32-bit one ("Best")
# is exported locally (Prototype/export_onnx.py) and only bundled when present.
set(SWELL_MODEL_FILES "${SWELL_MODELS}/voice_isolator_offline_int8.onnx")
if(EXISTS "${SWELL_MODELS}/voice_isolator_offline.onnx")
    list(APPEND SWELL_MODEL_FILES "${SWELL_MODELS}/voice_isolator_offline.onnx")
endif()

if(WIN32)
    set(SWELL_RUNTIME_FILES "${SWELL_ORT}/onnxruntime.dll" "${SWELL_ORT}/onnxruntime_providers_shared.dll")
elseif(APPLE)
    # Not built or tested yet (no Mac at hand): the dylib is copied next to the binary and found through @loader_path.
    file(GLOB SWELL_RUNTIME_FILES "${SWELL_ORT}/libonnxruntime*.dylib")
    set_target_properties(SwellSplit PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
endif()

foreach(format ${SWELL_FORMATS})
    set(target SwellSplit_${format})
    if(NOT TARGET ${target})
        continue()
    endif()
    if(format STREQUAL "Standalone" AND NOT APPLE)
        set(model_dir "$<TARGET_FILE_DIR:${target}>")
    else()
        set(model_dir "$<TARGET_FILE_DIR:${target}>/../Resources")   # plugin bundle: Contents/Resources
    endif()
    if(APPLE)
        set_target_properties(${target} PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${model_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SWELL_MODEL_FILES} "${model_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SWELL_RUNTIME_FILES} "$<TARGET_FILE_DIR:${target}>"
        COMMENT "Copying the models and ONNX Runtime next to ${target}")
endforeach()

# Headless check of the real processor (capture -> analyse -> stem playback), no DAW needed.
juce_add_console_app(SwellSplit_HostSimulation PRODUCT_NAME "SwellSplit_HostSimulation")
target_sources(SwellSplit_HostSimulation PRIVATE Tests/HostSimulation.cpp)
target_include_directories(SwellSplit_HostSimulation PRIVATE Source)
target_link_libraries(SwellSplit_HostSimulation PRIVATE SwellSplit swell_engine juce::juce_audio_formats)
if(APPLE)
    set_target_properties(SwellSplit_HostSimulation PROPERTIES BUILD_RPATH "@loader_path")
endif()
add_custom_command(TARGET SwellSplit_HostSimulation POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SWELL_RUNTIME_FILES}
        "${SWELL_MODELS}/voice_isolator_offline_int8.onnx" "$<TARGET_FILE_DIR:SwellSplit_HostSimulation>")
