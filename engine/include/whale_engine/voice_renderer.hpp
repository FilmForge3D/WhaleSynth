// Renders one unit as mono audio along the signal flow of synthesis §2:
// contour → oscillator bank and/or source mixture (crossfaded by the unit's excitation amount) →
// pulsing → + noise → formant bank → envelope (× pitch coupling). An active click group
// scales that tone by its tone level and adds its clicks before the envelope. An active second
// pitch adds a second bank with its own contour to the first, before pulsing; N7b: its own
// pulsing and click group (own random stream) shape it alone before that sum.
// N9b: connect() joins the next unit: the old call glides part of the way towards the new start
// before it ends; after a short gap the voice stays on (level dip), after a longer one it releases
// and start_joined() comes in from where the old call went. Join time grows with the interval;
// pulsing, noise and tilt follow the glide.
// N17: an active creak sounds over the unit's duration, beside its tone x tone level.
// N16: an active body takes the enveloped tone and the clicks and rings on after the unit, also
// under the next one; two bodies take turns, so a new note does not bend the last one's ring.
// Control values update on the fixed 32-sample grid, so the output is identical for any
// host block size. No allocation after prepare().
#pragma once

#include <whale_engine/control_clock.hpp>
#include <whale_engine/excitation.hpp>
#include <whale_engine/unit.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

// Plays one unit at a time.
class VoiceRenderer {
public:
    // Sets the sample rate and the seed from which all random streams of this voice derive.
    void prepare(double sample_rate, std::uint64_t seed);

    // Starts `unit`, transposed by `transpose_octaves` (0–3 for "making audible"): pitch,
    // formants and noise band move together, durations stay. Restarts all sub-blocks.
    void start(const Unit& unit, double transpose_octaves);

    // Replaces the playing unit's parameters without restarting it (sound lab sliders);
    // same transposition rules as start(). Takes effect at the next control tick.
    void update(const Unit& unit, double transpose_octaves);

    // Writes `samples` mono samples to `output` (overwrites); only a body's ring once finished.
    void render(float* output, int samples);

    // True while the unit or its release tail is still sounding (a body's ring does not count).
    bool is_active() const;

    // N16: true while a body still rings, also after the unit.
    bool is_ringing() const;

    // N9b: `unit` follows the current one after `gap_s`. The current call glides towards it over its
    // last part; gap < 30 ms = no release (level dips to `dip_db`), else call start_joined() after the gap.
    // `time_scale` stretches the interval-dependent join time. Acts as start() when nothing sounds.
    void connect(const Unit& unit, double transpose_octaves, double time_scale, double dip_db, double gap_s);

    // N9b: start() for a unit queued by connect() with a gap: it glides in from the old call's last pitch.
    void start_joined(const Unit& unit, double transpose_octaves);

    // True while a connect() without gap waits for the current unit's end.
    bool is_connect_pending() const;

private:
    // Copy of `unit` with pitch, formants and noise band moved by `transpose_octaves`.
    static Unit _transposed(const Unit& unit, double transpose_octaves);

    // Advances the contour and pushes new control values to every block.
    void _control_tick();

    // N16: hands the unit's body to the body whose turn it is.
    void _start_body();

    // N16: moves the unit's body to the pitch and bend at `progress` (0..1).
    void _tick_body(double progress);

    // N16: replaces `output` (tone plus clicks) by its dry share and adds the ringing bodies.
    void _apply_body(float* output, int samples);

    // Starts the click group and the second pitch of unit_ (fresh streams of this start).
    void _start_clicks_and_second();

    // N9b: switches to the pending unit, keeping oscillators, noise, formants and envelope running.
    void _join_pending();

    // N9b: bends the old call towards the next start over its last part; returns the dip level.
    double _apply_glide_out();

    // N9b: during a glide-in, moves pitch, pulsing, noise and tilt from the old unit's values; returns the dip level.
    double _apply_transition(PulseSettings& pulse, double tick_s);

    // N9b: remembers pitch, pulsing, noise and tilt of the sounding call as the glide-in's start.
    void _keep_join_origin();

    // N9b: ramps the per-sample dip gain towards `level` over the next control block.
    void _set_dip(double level);

    // Starts the next block of the oscillator bank and/or the source mixture, as the amount asks.
    void _tick_sources();

    // Advances both voices' courses to `progress`; `is_start` = jump there without a ramp.
    void _tick_courses(double progress, bool is_start);

    // Writes the unit's tone for `samples` samples: bank, source mixture or their crossfade.
    void _render_sources(float* output, int samples);

    // Renders up to one control block (`samples` ≤ CONTROL_BLOCK_SIZE) into `output`.
    void _render_chunk(float* output, int samples);

    // _render_chunk for a unit with an active creak: the unit's sound × tone level + creak.
    void _render_chunk_with_creak(float* output, int samples);

    // _render_chunk of everything but the creak.
    void _render_call(float* output, int samples);

    // _render_chunk for a unit with an active click group: tone × tone level + clicks, under the envelope.
    void _render_chunk_with_clicks(float* output, int samples);

    // Writes the second pitch's tone: bank, the unit's source mixture or their crossfade.
    void _render_second_sources(int samples);

    // Adds the second pitch to `output`: bank × tone level, own pulsing, own clicks (N5, N7b; only while active).
    void _add_second(float* output, int samples);

    // True when the second pitch's own pulsing is on (N7b: depth and rate above 0).
    bool _is_second_pulsed() const;

    // Adds the unit's noise to `output`, pulsed in step with the tone when its pulse depth asks.
    void _add_noise(float* output, int samples);

    // Writes the tone before the envelope: sources, pulsing, noise, formants.
    void _render_tone(float* output, int samples);

    double sample_rate_ = 48000.0;
    std::uint64_t seed_ = 0;
    std::uint64_t start_count_ = 0;
    Unit unit_{};
    ControlClock clock_{};
    PitchContour contour_{};
    OscillatorBank oscillators_{};
    HarmonicCourse course_{};            // N12d: level and overtones of the first voice over the unit
    HarmonicCourse second_course_{};
    float voice_level_ = 1.0f;           // the first voice's course level, ramped between ticks
    float voice_level_step_ = 0.0f;
    float second_gain_step_ = 0.0f;
    Excitation excitation_{};
    std::array<float, CONTROL_BLOCK_SIZE> excitation_buffer_{};
    double excitation_amount_ = 0.0;      // the unit's amount, clamped, as of the last control tick
    bool is_bank_current_ = true;         // false while amount 1 leaves the bank unticked
    bool is_excitation_current_ = false;  // false while amount 0 leaves the sources unticked
    PulseModulator pulse_{};
    NoiseSource noise_{};
    PulseModulator noise_pulse_{};       // N12c: the tone's rate and cycle, the noise's own depth and shape
    std::array<float, CONTROL_BLOCK_SIZE> noise_buffer_{};
    FormantBank formants_{};
    Envelope envelope_{};
    ClickTrain clicks_{};
    std::array<float, CONTROL_BLOCK_SIZE> click_buffer_{};
    PitchContour second_contour_{};
    OscillatorBank second_bank_{};
    Excitation second_excitation_{};     // N12d, computed only while its amount is above 0
    std::array<float, CONTROL_BLOCK_SIZE> second_buffer_{};
    float second_gain_ = 0.0f;
    PulseModulator second_pulse_{};
    ClickTrain second_clicks_{};
    std::array<float, CONTROL_BLOCK_SIZE> second_click_buffer_{};
    BalloonCreak creak_{};                // N17
    std::array<ModalBody, 2> bodies_{};   // N16
    std::size_t body_index_ = 0;          // the sounding unit's body
    std::array<float, CONTROL_BLOCK_SIZE> body_tone_{};
    double frequency_hz_ = 0.0;
    double coupling_gain_ = 1.0;
    bool is_course_fresh_ = true;        // the next tick is the first after start()
    bool is_active_ = false;
    bool is_released_ = false;
    Unit pending_unit_{};                // N9b: the unit connect() queued, already transposed
    bool is_connect_pending_ = false;    // joined without release at the current call's end
    bool is_glide_out_ = false;          // the current call bends towards the next start
    bool has_glide_in_ = false;          // start_joined() glides in from from_hz_
    double glide_out_s_ = 0.0;
    double glide_out_ratio_ = 1.0;       // frequency factor the bend reaches at the call's end
    double transition_s_ = 0.0;          // glide-in time
    double transition_position_ = 1.0;   // 0..1 through the glide-in; 1 = none running
    double transition_dip_ = 1.0;        // linear level at the join (1 = no dip: a gap separates the calls)
    double from_hz_ = 0.0;               // pitch where the old unit ended
    PulseSettings from_pulse_{};
    double from_noise_level_ = 0.0;
    double from_noise_pulse_depth_ = 0.0;
    double from_tilt_db_ = 0.0;
    float dip_gain_ = 1.0f;              // per-sample level of the join, ramped between ticks
    float dip_gain_step_ = 0.0f;
};

}  // namespace whale_engine
