// Balloon creak (species plan N17): the skin of a helium whale under tension. Stick-slip friction:
// the skin sticks, tension builds up, it slips with a short jerk, again and again. The longer it
// stuck, the stronger the jerk. Every jerk strikes the skin, a ModalBody with the mode ratios of a
// round membrane, whose pitch glides slowly while the skin stretches.
// The slip rate glides from start to end, wanders, and the creak swells in and dies away at its edges.
// Mono, accumulating, own random numbers, block-size independent, no allocation after prepare().
#pragma once

#include <whale_engine/modal_body.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <cstdint>

namespace whale_engine {

// Creak part of a unit (profile entry "creak") over contour.duration_s.
struct CreakSettings {
    bool is_active = false;
    double rate_hz = 14.0;            // slips per second at the start
    double rate_end_hz = 30.0;        // and at the end (geometric glide)
    double irregularity = 0.35;       // 0 = machine-like, 1 = very uneven slips
    double skin_hz = 320.0;           // lowest mode of the skin, already in the audible range
    double stretch_semitones = 4.0;   // its glide over the creak
    double decay_s = 0.12;            // time for the lowest mode to fall by 60 dB, higher ones faster
    double level_db = -12.0;          // of a slip after the mean interval
    double tone_level = 0.0;          // 0..1: share of the unit's own sound beside the creak
    // N17b ("through a balloon", listening round 2): both off by default.
    double high_pass_hz = 0.0;        // second-order high-pass on the creak, 0 = off
    double drive = 0.0;               // 0..1 soft saturation of the creak, 0 = off
};

class BalloonCreak {
public:
    // Sets the sample rate and the random stream; falls silent.
    void prepare(double sample_rate, std::uint64_t seed);
    // Creaks for `duration_s` from now on.
    void start(const CreakSettings& settings, double duration_s);
    // Adds `samples` samples to `output`.
    void render(float* output, int samples);
    // True until the last slip has rung out.
    [[nodiscard]] bool is_running() const { return elapsed_ < duration_samples_ || skin_.is_ringing(); }
    // Diagnostics: slips since prepare().
    [[nodiscard]] std::uint64_t slips_started() const { return started_; }

private:
    // Moves the skin's pitch, the slip rate and the edge fade to the current time.
    void _control_tick();
    // Starts one jerk and draws the time of the next.
    void _slip();
    // Value of the sounding jerk at the current sample.
    float _jerk();
    // N17b high-pass and saturation of one creak sample.
    float _colour(float value);

    double sample_rate_ = 48000.0;
    Random random_{0};
    CreakSettings settings_{};
    ModalBody skin_{};
    StateVariableFilter high_pass_{};
    double drive_gain_ = 1.0;         // N17b: input gain into tanh
    double drive_reference_ = 1.0;    // amplitude kept in place by the saturation
    double elapsed_ = 0.0;            // samples since start() (whole numbers)
    double duration_samples_ = 0.0;
    double next_slip_ = 0.0;
    double stuck_share_ = 1.0;        // last interval against the mean one
    double wander_ = 0.0;             // slow drift of the rate, octaves
    double slip_rate_hz_ = 1.0;
    double edge_gain_ = 0.0;
    double jerk_amplitude_ = 0.0;
    int jerk_length_ = 1;
    int jerk_position_ = 1;           // = length: no jerk sounding
    std::uint64_t started_ = 0;
};

}  // namespace whale_engine
