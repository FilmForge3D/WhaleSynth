# whale_profiles — reads species profiles from JSON into the engine's plain structs.
# The JSON dependency lives here so the engine core never sees it. The shipped profiles in
# data/*.json and the autoplayer's scenes in scenes/*.json are embedded as generated source.

# Embeds `directory`/*.json as whale_profiles::embedded::`function`() in the source `output`.
function(whale_profiles_embed directory function output)
    file(GLOB json_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${directory}/*.json")
    add_custom_command(
        OUTPUT "${output}"
        COMMAND ${CMAKE_COMMAND} -DDATA_DIR=${CMAKE_CURRENT_SOURCE_DIR}/${directory} -DFUNCTION=${function} -DOUTPUT=${output}
                -P ${PROJECT_SOURCE_DIR}/cmake/EmbedProfiles.cmake
        DEPENDS ${json_files} ${PROJECT_SOURCE_DIR}/cmake/EmbedProfiles.cmake
        COMMENT "Embedding profiles/${directory}/*.json"
        VERBATIM)
endfunction()

set(embedded_source "${CMAKE_CURRENT_BINARY_DIR}/profiles_embedded.cpp")
set(embedded_scenes "${CMAKE_CURRENT_BINARY_DIR}/scenes_embedded.cpp")
whale_profiles_embed(data entries "${embedded_source}")
whale_profiles_embed(scenes scene_entries "${embedded_scenes}")

add_library(whale_profiles STATIC
    src/profile_loader.cpp
    src/scene_loader.cpp
    src/unit_json.cpp
    "${embedded_source}"
    "${embedded_scenes}")
target_include_directories(whale_profiles PUBLIC include PRIVATE src)
target_compile_features(whale_profiles PUBLIC cxx_std_20)
target_link_libraries(whale_profiles
    PUBLIC whale_engine
    PRIVATE nlohmann_json::nlohmann_json walsynth_warnings)

if(BUILD_TESTING)
    add_executable(whale_profiles_tests tests/benchmark_tests.cpp tests/glide_vibrato_tests.cpp tests/profile_loader_tests.cpp tests/scene_loader_tests.cpp tests/species_guard_tests.cpp tests/texture_regression_tests.cpp tests/unit_json_tests.cpp tests/unit_start_tests.cpp tests/pitch_wander_tests.cpp)
    target_link_libraries(whale_profiles_tests PRIVATE
        whale_profiles walsynth_warnings Catch2::Catch2WithMain)
    target_compile_definitions(whale_profiles_tests PRIVATE
        WHALE_PROFILE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    catch_discover_tests(whale_profiles_tests)
endif()
