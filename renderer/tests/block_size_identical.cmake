# CTest script: renders PROFILE for one minute at block sizes 64, 512 and 1013
# without writing a file and fails unless the printed sample hashes are identical.
# Inputs: RENDERER (whalerender path), PROFILE (embedded profile id) or SCENE (embedded scene id).

if(DEFINED SCENE)
    set(source --scene "${SCENE}")
else()
    set(source --profile "${PROFILE}")
endif()

set(hashes "")
foreach(block 64 512 1013)
    execute_process(COMMAND "${RENDERER}" ${source} --seed 42 --minutes 1 --block ${block} -
        RESULT_VARIABLE result OUTPUT_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "block ${block}: render failed (${result})\n${output}")
    endif()
    string(REGEX MATCH "hash ([0-9a-f]+)" found "${output}")
    if(NOT found)
        message(FATAL_ERROR "block ${block}: no hash in output\n${output}")
    endif()
    list(APPEND hashes "${CMAKE_MATCH_1}")
    message(STATUS "block ${block}: ${CMAKE_MATCH_1}")
endforeach()
list(REMOVE_DUPLICATES hashes)
list(LENGTH hashes distinct)
if(NOT distinct EQUAL 1)
    message(FATAL_ERROR "${source}: output depends on the block size: ${hashes}")
endif()
