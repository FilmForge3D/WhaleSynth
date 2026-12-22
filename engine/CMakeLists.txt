# whale_engine — the synthesis core (voice, environment, output safety). No JUCE,
# no allocation-hungry dependencies, so it stays portable to small targets.

add_library(whale_engine STATIC
    src/air_absorption.cpp
    src/ambience.cpp
    src/balloon_creak.cpp
    src/bang.cpp
    src/bubble_burst.cpp
    src/bubble_ring.cpp
    src/click_train.cpp
    src/control_clock.cpp
    src/distance_model.cpp
    src/doppler.cpp
    src/medium.cpp
    src/microphone_mix.cpp
    src/modal_body.cpp
    src/multipath_echo.cpp
    src/narrowband_noise.cpp
    src/ocean_environment.cpp
    src/output_safety.cpp
    src/envelope.cpp
    src/excitation.cpp
    src/excitation_weights.cpp
    src/formant_bank.cpp
    src/granular_delay.cpp
    src/harmonic_course.cpp
    src/noise.cpp
    src/oscillator_bank.cpp
    src/partial_table.cpp
    src/pitch_contour.cpp
    src/profile.cpp
    src/propagation.cpp
    src/pulse_modulator.cpp
    src/pulse_source.cpp
    src/random.cpp
    src/resonator_source.cpp
    src/scene_controls.cpp
    src/scene_engine.cpp
    src/singing_floor.cpp
    src/slow_noise.cpp
    src/smoothed_value.cpp
    src/song_engine.cpp
    src/song_grammar.cpp
    src/state_variable_filter.cpp
    src/stationary_state.cpp
    src/stereo_placer.cpp
    src/test_units.cpp
    src/version.cpp
    src/vocal_tract.cpp
    src/voice_renderer.cpp
    src/whale_group.cpp
    src/whale_voice.cpp
    src/waves.cpp
    src/wind.cpp)
target_include_directories(whale_engine PUBLIC include)
target_compile_features(whale_engine PUBLIC cxx_std_20)
target_link_libraries(whale_engine PRIVATE walsynth_warnings)
target_compile_definitions(whale_engine PRIVATE
    WHALE_ENGINE_VERSION="${PROJECT_VERSION}")

if(BUILD_TESTING)
    add_executable(whale_engine_tests
        tests/ambience_tests.cpp
        tests/balloon_creak_tests.cpp
        tests/bang_tests.cpp
        tests/bubble_burst_tests.cpp
        tests/click_train_tests.cpp
        tests/control_tests.cpp
        tests/excitation_tests.cpp
        tests/filter_noise_envelope_tests.cpp
        tests/granular_delay_tests.cpp
        tests/harmonic_course_tests.cpp
        tests/legato_tests.cpp
        tests/medium_tests.cpp
        tests/microphone_mix_tests.cpp
        tests/modal_body_tests.cpp
        tests/noise_pulse_tests.cpp
        tests/ocean_environment_tests.cpp
        tests/oscillator_tests.cpp
        tests/output_safety_tests.cpp
        tests/pitch_contour_tests.cpp
        tests/random_tests.cpp
        tests/repeat_drift_tests.cpp
        tests/scene_controls_tests.cpp
        tests/second_pitch_tests.cpp
        tests/singing_floor_tests.cpp
        tests/song_grammar_tests.cpp
        tests/version_tests.cpp
        tests/vocal_tract_tests.cpp
        tests/voice_environment_tests.cpp
        tests/voice_tests.cpp
        tests/whale_group_tests.cpp
        tests/whale_voice_tests.cpp
        tests/waves_tests.cpp
        tests/wind_tests.cpp)
    target_link_libraries(whale_engine_tests PRIVATE
        whale_engine walsynth_warnings Catch2::Catch2WithMain)
    catch_discover_tests(whale_engine_tests)
endif()
