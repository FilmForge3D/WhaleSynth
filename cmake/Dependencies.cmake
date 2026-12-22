# Every third-party dependency, pinned to a release tag and its commit hash.
# FetchContent takes the hash; the tag is noted beside it for humans.

include(FetchContent)

# JUCE 8.0.17-security
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        dabd5ad13cd869cba41046947fffc8e5ce5cd662
    GIT_SHALLOW    FALSE
    SYSTEM)

# Catch2 v3.16.1
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        08092139210881f01a34e60c5f2fd6afa0ea4024
    SYSTEM)

# nlohmann/json v3.12.0
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        55f93686c01528224f448c19128836e7df245f72
    SYSTEM)

set(JSON_BuildTests OFF CACHE INTERNAL "")

FetchContent_MakeAvailable(juce Catch2 nlohmann_json)

list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
