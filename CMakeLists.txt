# Walsynth — generative whale-song synthesizer: engine, profiles, renderer.
cmake_minimum_required(VERSION 4.2)

project(walsynth VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(Runtime)
include(Warnings)
include(Dependencies)

add_subdirectory(engine)
add_subdirectory(profiles)
add_subdirectory(renderer)
add_subdirectory(autoplayer)

include(Packaging)
