# Runtime linkage shared by every target: a plugin must load on a machine
# without a matching C++ runtime installed.
# Must be included before any dependency is fetched so their targets inherit it.

# Static MSVC runtime (/MT, /MTd) — no VC++ redistributable needed on the target.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Static libstdc++/libgcc on Linux; glibc stays dynamic (built against an old one, see R2).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_link_options(-static-libstdc++ -static-libgcc)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
