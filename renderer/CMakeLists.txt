# whalerender — offline command-line renderer: profile + seed (song) or test unit / unit JSON in,
# WAV out. No JUCE.

add_executable(whalerender
    src/main.cpp
    src/signal_statistics.cpp
    src/wav_writer.cpp)
target_compile_features(whalerender PRIVATE cxx_std_20)
target_link_libraries(whalerender PRIVATE whale_engine whale_profiles walsynth_warnings)

if(BUILD_TESTING)
    add_test(NAME whalerender_version COMMAND whalerender --version)
    set_tests_properties(whalerender_version PROPERTIES PASS_REGULAR_EXPRESSION "whalerender ${PROJECT_VERSION}")
    add_test(NAME whalerender_help COMMAND whalerender --help)
    set_tests_properties(whalerender_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage:")
    add_test(NAME whalerender_unknown_option COMMAND whalerender --bogus)
    set_tests_properties(whalerender_unknown_option PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_unknown_unit COMMAND whalerender --unit nonexistent out.wav)
    set_tests_properties(whalerender_unknown_unit PROPERTIES WILL_FAIL TRUE)
    # Renders a real unit; exit 0 means the statistics were within limits.
    add_test(NAME whalerender_unit COMMAND whalerender --unit grunt ${CMAKE_CURRENT_BINARY_DIR}/grunt_test.wav)
    # Plan E9b: exported unit JSON renders bit-identical to --unit, for every test unit.
    foreach(unit whoop_up moan_down grunt creak squeak call_a call_b)
        add_test(NAME whalerender_unit_json_${unit}
            COMMAND ${CMAKE_COMMAND} -DRENDERER=$<TARGET_FILE:whalerender> -DUNIT=${unit}
                    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/unit_json_${unit}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit_json_identical.cmake)
    endforeach()
    # Plan E20: both species render a song; E21a: identical hash at block sizes 64/512/1013.
    foreach(profile humpback blue sfx_vast dolphin sperm orca beluga pilot narwhal beaked
            bowhead minke fin right gray brydes seal_water seal_air
            helium crystal metal star sfx_abyss sfx_drift sfx_nightmare)
        add_test(NAME whalerender_profile_${profile}
            COMMAND whalerender --profile ${profile} --minutes 0.5 ${CMAKE_CURRENT_BINARY_DIR}/${profile}_test.wav)
        add_test(NAME whalerender_block_size_${profile}
            COMMAND ${CMAKE_COMMAND} -DRENDERER=$<TARGET_FILE:whalerender> -DPROFILE=${profile}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/block_size_identical.cmake)
        # E21b: one hour without NaN or level outliers; label "long", excluded from the default presets.
        add_test(NAME whalerender_hour_${profile} COMMAND whalerender --profile ${profile} --seed 7 --minutes 60 -)
        set_tests_properties(whalerender_hour_${profile} PROPERTIES LABELS long TIMEOUT 3600)
    endforeach()
    # A7: every shipped scene of the autoplayer renders, block-size independent; three hours without
    # NaN or level outliers (label "long"; the active scene has the full eight animals).
    foreach(scene calm active single upper_air arctic antarctic norway azores hawaii monterey maine deep dream nightmare)
        add_test(NAME whalerender_scene_${scene} COMMAND whalerender --scene ${scene} --minutes 0.5 -)
        add_test(NAME whalerender_scene_block_size_${scene}
            COMMAND ${CMAKE_COMMAND} -DRENDERER=$<TARGET_FILE:whalerender> -DSCENE=${scene}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/block_size_identical.cmake)
    endforeach()
    add_test(NAME whalerender_unknown_scene COMMAND whalerender --scene nowhere -)
    set_tests_properties(whalerender_unknown_scene PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_scene_three_hours COMMAND whalerender --scene active --minutes 180 -)
    set_tests_properties(whalerender_scene_three_hours PROPERTIES LABELS long TIMEOUT 10800)
    # N14: an approaching whale with the pitch shift on; a wrong value is refused.
    add_test(NAME whalerender_doppler
             COMMAND whalerender --profile humpback --minutes 0.5 --distance 0.6 --distance-end 0.1 --doppler on -)
    # N15: helium share and altitude; out of range is refused.
    add_test(NAME whalerender_helium COMMAND whalerender --profile humpback --minutes 0.5 --fill 1 --altitude 8000 -)
    add_test(NAME whalerender_wind COMMAND whalerender --profile seal_air --minutes 0.5 --wind-db -35 --gust 1 -)
    # Unit timeline for listening feedback; a path that cannot be written is refused.
    add_test(NAME whalerender_events COMMAND whalerender --profile humpback --minutes 0.5
             --events ${CMAKE_CURRENT_BINARY_DIR}/events.txt -)
    add_test(NAME whalerender_bad_events COMMAND whalerender --profile humpback --minutes 0.1
             --events ${CMAKE_CURRENT_BINARY_DIR}/missing/folder/events.txt -)
    set_tests_properties(whalerender_bad_events PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_bad_gust COMMAND whalerender --profile seal_air --gust 2 -)
    set_tests_properties(whalerender_bad_gust PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_bad_fill COMMAND whalerender --profile humpback --fill 2.5 -)
    set_tests_properties(whalerender_bad_fill PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_bad_doppler COMMAND whalerender --profile humpback --doppler maybe -)
    set_tests_properties(whalerender_bad_doppler PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_unknown_profile COMMAND whalerender --profile nonexistent -)
    set_tests_properties(whalerender_unknown_profile PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_ambience_controls
             COMMAND whalerender --profile humpback --minutes 0.05 --background-db 25.7 --bubbles 5 -)
    add_test(NAME whalerender_pause_controls
             COMMAND whalerender --profile humpback --minutes 0.5 --pause-stretch 1.5 --phrase-gap 3 --theme-pause off --theme-pause-chance 0.5 --whale-bubbles off --chain-structure 0.2 -)
    add_test(NAME whalerender_negative_pause COMMAND whalerender --profile humpback --phrase-gap -1 -)
    set_tests_properties(whalerender_negative_pause PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_bad_whale_bubbles COMMAND whalerender --profile humpback --whale-bubbles maybe -)
    set_tests_properties(whalerender_bad_whale_bubbles PROPERTIES WILL_FAIL TRUE)
    add_test(NAME whalerender_bubbles_out_of_range COMMAND whalerender --profile humpback --bubbles 5.5 -)
    set_tests_properties(whalerender_bubbles_out_of_range PROPERTIES WILL_FAIL TRUE)
    # N2: a unit JSON with a click group renders through the same path (exit 0 = level within limits).
    add_test(NAME whalerender_unit_json_clicks COMMAND whalerender --unit-json ${CMAKE_CURRENT_SOURCE_DIR}/tests/click_unit.json ${CMAKE_CURRENT_BINARY_DIR}/click_unit.wav)
    # N16: clicks through a modal body.
    add_test(NAME whalerender_unit_json_body COMMAND whalerender --unit-json ${CMAKE_CURRENT_SOURCE_DIR}/tests/body_unit.json ${CMAKE_CURRENT_BINARY_DIR}/body_unit.wav)
    # N20: ice cracks, an accelerating crackle through a glass body.
    add_test(NAME whalerender_unit_json_ice COMMAND whalerender --unit-json ${CMAKE_CURRENT_SOURCE_DIR}/tests/ice_unit.json ${CMAKE_CURRENT_BINARY_DIR}/ice_unit.wav)
    add_test(NAME whalerender_bad_unit_json COMMAND whalerender --unit-json ${CMAKE_CURRENT_SOURCE_DIR}/tests/bad_unit.json out.wav)
    set_tests_properties(whalerender_bad_unit_json PROPERTIES WILL_FAIL TRUE)
endif()
