set(plugin_formats VST3 Standalone)
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND plugin_formats AU)
endif()

juce_add_plugin(BOKEH
    COMPANY_NAME "VibePlugins"
    BUNDLE_ID com.vibeplugins.bokeh
    PLUGIN_MANUFACTURER_CODE Vibe
    PLUGIN_CODE Bkeh
    PRODUCT_NAME "BOKEH"
    FORMATS ${plugin_formats}
    COPY_PLUGIN_AFTER_BUILD FALSE
)

target_sources(BOKEH PRIVATE PluginProcessor.cpp)

target_compile_definitions(BOKEH PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(BOKEH PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
)

juce_add_binary_data(BokehScene HEADER_NAME SceneData.h NAMESPACE SceneData SOURCES image-dim.png BOKEH_logo.png)
target_link_libraries(BOKEH PRIVATE BokehScene)

target_compile_features(BOKEH PRIVATE cxx_std_17)
