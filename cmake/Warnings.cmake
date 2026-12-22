# Interface target `walsynth_warnings`: warnings as errors for our own targets only.
# Third-party targets never link it.

add_library(walsynth_warnings INTERFACE)

if(MSVC)
    target_compile_options(walsynth_warnings INTERFACE /W4 /WX /permissive-)
else()
    target_compile_options(walsynth_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()
