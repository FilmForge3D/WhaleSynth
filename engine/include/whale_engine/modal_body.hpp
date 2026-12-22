// Modal body (species plan N16): a struck or sung-at object such as a bell, a ship's hull or a
// glass shard, as up to 16 decaying resonances at free ratios to a base frequency.
// Each mode is a rotating, shrinking phasor, so its frequency and decay may change at any time
// without a level jump, and it can never grow. The unit's tone drives a mode like a voice in front
// of a resonant object (a partial on the mode comes out at its own level), clicks strike it (a mode
// at the click's centre frequency starts at the click's peak).
// The ring outlasts the unit; mono, no random numbers, block-size independent, no allocation.
#pragma once

#include <array>
#include <cstddef>

namespace whale_engine {

inline constexpr std::size_t MAX_BODY_MODES = 16;

struct BodyMode {
    double ratio = 1.0;      // to the body's base frequency
    double decay_s = 1.0;    // time to fall by 60 dB
    double level_db = 0.0;
};

// Body part of a unit (profile entry "body"); is_active false = the unit sounds as it is.
struct BodySettings {
    bool is_active = false;
    double base_hz = 200.0;           // not transposed: the object already sounds in the audible range
    bool is_following_pitch = false;  // base frequency = the unit's pitch instead of base_hz
    double bend_semitones = 0.0;      // glide of the base over the unit (a flexing hull, a shard giving way)
    double level_db = 0.0;            // of the resonances
    double dry_level = 0.0;           // 0..1: share of the unit's own sound beside the body
    std::array<BodyMode, MAX_BODY_MODES> modes{};
    std::size_t mode_count = 1;
};

class ModalBody {
public:
    // Sets the sample rate and falls silent.
    void prepare(double sample_rate);
    // Takes the body of a new unit; what still rings goes on in the new modes. `click_centre_hz` and
    // `click_length_s` describe the clicks that strike it (0 = none).
    void start(const BodySettings& settings, double click_centre_hz, double click_length_s);
    // Moves all modes to their ratio of `base_hz` (per control tick).
    void set_base_hz(double base_hz);
    // Adds the resonances to `output`, driven by `tone` and struck by `strikes` (either may be null = silent).
    void render(const float* tone, const float* strikes, float* output, int samples);
    // True until every mode has fallen below -120 dB.
    [[nodiscard]] bool is_ringing() const { return is_ringing_; }

private:
    struct Mode {
        double real = 0.0;        // phasor state
        double imaginary = 0.0;
        double turn_real = 0.0;   // rotation and decay per sample
        double turn_imaginary = 0.0;
        double tone_gain = 0.0;
        double strike_gain = 0.0;
    };

    // One sample of all modes.
    double _next(double tone, double strike);
    // Looks every 32 samples whether the ring has died away; clears it then.
    void _check_silence(bool has_input);

    double sample_rate_ = 48000.0;
    BodySettings settings_{};
    double strike_share_ = 0.0;   // strike gain of a mode at level 0 dB
    std::array<Mode, MAX_BODY_MODES> modes_{};
    int since_check_ = 0;
    bool has_recent_input_ = false;
    bool is_ringing_ = false;
};

}  // namespace whale_engine
