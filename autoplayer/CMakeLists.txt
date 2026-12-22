# walsynth_autoplayer — standalone autoplayer: JUCE GUI app that plays scenes
# through whale_engine::SceneEngine. The graphics come straight from design/, so a corrected SVG
# reaches the app with the next build.

file(GLOB autoplayer_art CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/design/whale-styles/r4/*.svg"
    "${PROJECT_SOURCE_DIR}/design/whale-styles/fantasy/*.svg"
    "${PROJECT_SOURCE_DIR}/design/scene/*.svg"
    "${PROJECT_SOURCE_DIR}/design/autoplayer/icon.svg")
# Replaced by the one in fantasy/; pictures are found by file name.
list(REMOVE_ITEM autoplayer_art "${PROJECT_SOURCE_DIR}/design/whale-styles/r4/helium.svg")
juce_add_binary_data(walsynth_autoplayer_art
    HEADER_NAME autoplayer_art.h
    NAMESPACE autoplayer_art
    SOURCES ${autoplayer_art})

set(WALSYNTH_AUTOPLAYER_SOURCES
    src/art_library.cpp
    src/autoplayer_core.cpp
    src/autoplayer_view.cpp
    src/carry_layer.cpp
    src/control_row.cpp
    src/look.cpp
    src/scene_store.cpp
    src/shelf.cpp
    src/species_table.cpp
    src/stage.cpp
    src/stage_backdrop.cpp
    src/stage_layout.cpp)

# Settings shared by the app and its smoke test.
function(walsynth_autoplayer_configure target)
    target_include_directories(${target} PRIVATE src)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:${target},JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:${target},JUCE_VERSION>"
        # JACK beside ALSA; needs its header to build, the library only when it is used.
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>)
    target_link_libraries(${target} PRIVATE
        whale_engine
        whale_profiles
        walsynth_autoplayer_art
        juce::juce_audio_utils
        walsynth_warnings
        juce::juce_recommended_config_flags)
endfunction()

juce_add_gui_app(walsynth_autoplayer
    PRODUCT_NAME "Walsynth Autoplayer"
    COMPANY_NAME "OtterTech"
    BUNDLE_ID "de.ottertech.walsynthautoplayer"
    ICON_BIG "${PROJECT_SOURCE_DIR}/design/autoplayer/icon.svg")
target_sources(walsynth_autoplayer PRIVATE src/main.cpp ${WALSYNTH_AUTOPLAYER_SOURCES})
walsynth_autoplayer_configure(walsynth_autoplayer)

if(BUILD_TESTING)
    # Same sources in a console app: plays, operates and draws without an audio device or a window.
    juce_add_console_app(walsynth_autoplayer_smoke PRODUCT_NAME "Walsynth Autoplayer Smoke")
    target_sources(walsynth_autoplayer_smoke PRIVATE tests/autoplayer_smoke_test.cpp ${WALSYNTH_AUTOPLAYER_SOURCES})
    walsynth_autoplayer_configure(walsynth_autoplayer_smoke)
    add_test(NAME walsynth_autoplayer_smoke COMMAND walsynth_autoplayer_smoke "${CMAKE_CURRENT_BINARY_DIR}/smoke")
endif()
