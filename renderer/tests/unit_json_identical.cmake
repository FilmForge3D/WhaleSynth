# CTest script: exports test unit UNIT as JSON, renders it once with --unit and once
# with --unit-json, and fails unless both WAV files are byte-identical.
# Inputs: RENDERER (whalerender path), UNIT (test unit name), WORK (scratch directory).

file(MAKE_DIRECTORY "${WORK}")

function(_run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_QUIET)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "failed (${result}): ${ARGN}")
    endif()
endfunction()

_run("${RENDERER}" --export-unit "${UNIT}" "${WORK}/unit.json")
_run("${RENDERER}" --unit "${UNIT}" "${WORK}/from_name.wav")
_run("${RENDERER}" --unit-json "${WORK}/unit.json" "${WORK}/from_json.wav")
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${WORK}/from_name.wav" "${WORK}/from_json.wav"
    RESULT_VARIABLE differs)
if(NOT differs EQUAL 0)
    message(FATAL_ERROR "${UNIT}: --unit-json render differs from --unit")
endif()
