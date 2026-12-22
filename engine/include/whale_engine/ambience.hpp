// Underwater ambience around the song (plan T9e, prototype `tools/analysis/whale_analysis/ocean.py`,
// docs/ozean-atmo.md sections 7-9): the "wobble", low turbulence noise of two independent
// hydrophones with a slow swell shared by both and a gust of their own. Part 2 adds the events of
// the prototype: single bubbles (Poisson, rate following the swell, small and large) and bursts of
// large bubbles; both are damped sinusoids at the Minnaert pitch that bypass the 800 Hz low-pass.
// Part 3 adds the background layer of the prototype: steady Gaussian noise in the steep PMEL
// band (about 92-450 Hz), independent per channel, added last (after the low-pass, bypassing it),
// on its own random streams; off by default. The module level is the wobble's stereo RMS in dBFS;
// events sit `events_vs_wobble_db` (-6) under it, the layer sits `background_level_db` over it.
// Output is added to the buffers (accumulating); block-size independent, deterministic per seed,
// no allocation after prepare().
#pragma once

#include <whale_engine/bubble_ring.hpp>
#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// A level at or under this value switches the ambience off (process() leaves the buffers alone).
inline constexpr float AMBIENCE_SILENT_DB = -120.0F;

// Upper limit of poles in the 1/f noise filter bank (one per half octave from 1 Hz).
inline constexpr std::size_t AMBIENCE_MAX_POLES = 27;

// Bubbles sounding at once. A burst of the default distribution peaks at about 30 bubbles in
// flight (estimate: count 80 x e^(0.4 z) over a rise time of duration / 6, each ringing 6-130 ms;
// about 70 at a joint 3-sigma burst), so 128 is not reached in practice; a full pool skips the new
// bubble and `events_dropped()` counts it.
inline constexpr std::size_t AMBIENCE_MAX_BUBBLES = 128;

// Bursts running at once (rate 2 per minute, up to about 10 s long: overlap is rare); a full table
// skips the new burst.
inline constexpr std::size_t AMBIENCE_MAX_BURSTS = 4;

// Biquads of the background filter: an 8th-order elliptic high-pass (4 sections) and an 8th-order
// elliptic low-pass (4 sections).
inline constexpr std::size_t AMBIENCE_BACKGROUND_SECTIONS = 8;

// `background_level_db` for the two references of the prototype (docs/ozean-atmo.md section 9,
// `ocean.background_offset_db`): the layer sits 35.5 dB (NOAA song) or 7.3 dB (PMEL humpback) under
// the loud calls of a song at -25 dBFS RMS with the wobble at -54 dBFS. The offset follows the wobble
// level, not the song, so at another song level these are only starting points.
inline constexpr float AMBIENCE_BACKGROUND_NOAA_DB = -2.5F;
inline constexpr float AMBIENCE_BACKGROUND_PMEL_DB = 25.7F;

// Upper limit of the bubble amount control `events_rate_scale` (0 = none, 1 = prototype rates;
// 5 is the maximum, user listening decision 2026-12-04, was 4). set() clamps to 0..this.
inline constexpr float AMBIENCE_BUBBLES_MAX = 5.0F;

struct AmbienceSettings {
    // Stereo RMS of the wobble in dBFS; -54 is the T9c prototype default (listening-approved).
    float level_db = -54.0F;
    // Multiplies the rate of single bubbles and of bursts (1 = prototype rates, 0 = no new events;
    // default 3 by user listening decision 2026-12-04, T9g);
    // set() clamps it to 0..AMBIENCE_BUBBLES_MAX.
    float events_rate_scale = 3.0F;
    // Stereo RMS of the background layer in dB relative to `level_db`; at or under
    // AMBIENCE_SILENT_DB (default) the layer is off and the output is exactly that of the module
    // without it. Only audible while `level_db` itself is above AMBIENCE_SILENT_DB.
    float background_level_db = AMBIENCE_SILENT_DB;
};

// Internal: second-order section (direct form, transposed), coefficients normalised to a0 = 1.
struct AmbienceBiquad {
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double state_one = 0.0;
    double state_two = 0.0;

    // Filters one sample.
    double process(double input) {
        const double output = b0 * input + state_one;
        state_one = b1 * input - a1 * output + state_two;
        state_two = b2 * input - a2 * output;
        return output;
    }
};

// Internal: unit-variance slow noise made of two sections (band-pass, or low-pass plus a
// pass-through section) running at the control tick rate.
struct AmbienceModulator {
    std::array<AmbienceBiquad, 2> sections{};
    double scale = 1.0;

    // Filters one white-noise sample of unit variance into one modulator value.
    double step(double white) { return scale * sections[1].process(sections[0].process(white)); }
};

class Ambience {
public:
    // Sets the sample rate and seed, calibrates the level and runs the start-up transients.
    void prepare(double sample_rate, std::uint64_t seed);
    // Returns to the state right after prepare() (same seed, same output).
    void reset();
    // Applies `settings`; the level ramps within one control tick (32 samples).
    void set(const AmbienceSettings& settings);
    // Adds `samples` samples of stereo ambience to `left` and `right`.
    void process(float* left, float* right, int samples);

    // Diagnostics since prepare()/reset(): single bubbles and bursts scheduled, events skipped
    // because the pool was full.
    std::uint64_t bubbles_started() const { return bubbles_started_; }
    std::uint64_t bursts_started() const { return bursts_started_; }
    std::uint64_t events_dropped() const { return events_dropped_; }

private:
    // One ringing bubble, waiting `delay` samples first.
    struct Bubble {
        int delay = 0;
        int remaining = 0;   // samples left to render; 0 = slot free
        BubbleRing ring{};
        double left_amplitude = 0.0;
        double right_amplitude = 0.0;
    };

    // Physical description of a bubble before it is turned into a Bubble.
    struct BubbleSpec {
        double frequency_hz = 0.0;
        double quality = 0.0;
        double level_db = 0.0;   // first-period level over the event reference power
        double angle = 0.0;      // pan angle, 0 = left, pi/2 = right
    };

    // One running burst: bubble times are drawn one at a time as sorted order statistics.
    struct Burst {
        int remaining = 0;           // bubbles not yet started; 0 = slot free
        double previous_cdf = 0.0;   // cumulative position of the last drawn bubble
        double start_sample = 0.0;
        double duration_s = 0.0;
        double centre_angle = 0.0;
        double next_sample = 0.0;    // absolute start of the next bubble
    };


    struct Channel {
        Random noise{0};
        std::array<double, AMBIENCE_MAX_POLES> pole_states{};
        AmbienceBiquad high_pass{};
        double low_pass_state = 0.0;
        double low_pass_coefficient = 0.0;
        std::array<AmbienceBiquad, 2> split{};
        AmbienceModulator gust{};
        double level_gain = 1.0;   // linear gain of the swell and gust, without the module level
        double gain = 0.0;
        double target_gain = 0.0;
        double gain_step = 0.0;
        Random background_noise{0};
        std::array<AmbienceBiquad, AMBIENCE_BACKGROUND_SECTIONS> background{};
    };

    void _design_background();
    double _background_sample(Channel& channel);
    void _render_background(float* left, float* right, int samples);
    void _initialise();
    void _advance_tick();
    void _snap_gains();
    void _run(float* left, float* right, int samples);
    void _render(Channel& channel, float* output, int samples);
    void _initialise_events();
    void _schedule_events();
    void _start_burst(double start_sample);
    void _draw_next_burst_bubble(Burst& burst);
    void _spawn_burst_bubbles(Burst& burst, double tick_start);
    static BubbleSpec _make_spec(double radius_m, double base_level_db, double tail_db, Random& random);
    void _spawn_bubble(const BubbleSpec& spec, int delay);
    void _render_events(float* left, float* right, int samples);

    double sample_rate_ = 48000.0;
    std::uint64_t seed_ = 0;
    AmbienceSettings settings_{};
    double normalisation_ = 1.0;   // 1 / RMS of the unscaled chain, over the level distribution
    double scale_ = 0.0;           // linear output scale; 0 = silent
    int phase_ = 0;                // samples left in the current control tick
    bool has_rendered_ = false;
    std::size_t pole_count_ = 0;
    std::array<double, AMBIENCE_MAX_POLES> pole_decays_{};
    std::array<double, AMBIENCE_MAX_POLES> pole_weights_{};
    // Background layer: filter coefficients (state-free copies, designed in prepare()), the linear
    // gain that gives unit stereo RMS, and the gain ramp after a level change (per sample).
    std::array<AmbienceBiquad, AMBIENCE_BACKGROUND_SECTIONS> background_design_{};
    bool has_background_ = false;
    double background_normalisation_ = 1.0;
    double background_target_ = 0.0;   // 0 = off
    double background_gain_ = 0.0;
    double background_step_ = 0.0;
    int background_ramp_left_ = 0;
    Random control_{0};
    AmbienceModulator swell_{};
    std::array<Channel, 2> channels_{};

    // Events. Times are absolute sample positions; scheduling runs once per control tick, so the
    // output does not depend on the host block size.
    static constexpr std::size_t BURST_GRID_POINTS = 600;
    std::array<double, BURST_GRID_POINTS> burst_cdf_{};   // cumulative burst density on the grid
    Random bubble_random_{0};
    Random burst_random_{0};
    double swell_value_ = 0.0;    // unit-sd swell of the current tick
    double bubble_wait_ = 0.0;    // Exp(1) intensity left until the next single bubble
    double burst_wait_ = 0.0;
    std::int64_t tick_index_ = 0;
    std::uint64_t bubbles_started_ = 0;
    std::uint64_t bursts_started_ = 0;
    std::uint64_t events_dropped_ = 0;
    std::array<Bubble, AMBIENCE_MAX_BUBBLES> bubbles_{};
    std::array<Burst, AMBIENCE_MAX_BURSTS> bursts_{};
};

}  // namespace whale_engine
