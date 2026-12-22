// Click generator of a unit (species plan N2, group "clicks"): a train of short clicks for
// echolocation, codas, creaks and buzzes. A click is a Hann-windowed sine burst (a Gabor click):
// the same as a windowed impulse through a band-pass, with the centre frequency as its spectral
// centroid and a bandwidth of about 2 / length. A click can carry decaying copies a few ms later
// (multipulse: the sperm whale's head reflection). The rate glides geometrically from `rate_hz`
// to `rate_end_hz` over the unit, each interval scattered by `jitter`; a coda replaces the rate
// with a fixed list of intervals, played once or repeated. In burst-pulse mode the rate
// follows the unit's pitch contour (set_rate_hz per control tick), so a fast train is heard as a
// tone gliding with the contour (orca call, dolphin squeal). Clicks are not transposed with the
// species' audible octaves: they are synthesised directly in the audible band (synthesis §8).
// N7c body (catalogue gap L3): each click can start a low, exponentially decaying sine as well
// (the dull knock of orca echolocation and pilot-whale grunts, 30-40 ms, 100-600 Hz).
// N12a bang (bang.hpp): each click can also fire a broadband noise hit with a delayed tail.
// Mono, accumulating, deterministic per seed, block-size independent, no allocation after
// prepare().
#pragma once

#include <whale_engine/bang.hpp>
#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// Coda length: sperm whale codas have 3-20 clicks (Watkins and Schevill 1977); 16 intervals
// cover the long ones.
inline constexpr std::size_t MAX_CODA_INTERVALS = 16;
// Pulses per click: the sperm whale's multipulse shows 2-5 decaying pulses (Møhl et al. 2003).
inline constexpr std::size_t MAX_CLICK_PULSES = 6;
// Pulses sounding at once (each pulse of a multipulse click counts). At the loader's top rate
// of 1000/s with single 5 ms clicks about 5 sound at once; 6 pulses 8 ms apart at 20/s about 6.
// A full pool skips the new pulse (counted in pulses_dropped()).
inline constexpr std::size_t CLICK_TRAIN_MAX_PULSES = 256;
// Click waveform table: 5 ms (the loader's longest click) at 192 kHz is 960 samples.
inline constexpr std::size_t CLICK_TABLE_SAMPLES = 1024;
// Body table: five decay times of the loader's longest body (30 ms) at 48 kHz are 7200 samples;
// at higher rates the tail is cut where it has fallen by 43 dB or more.
inline constexpr std::size_t CLICK_BODY_TABLE_SAMPLES = 8192;

// N12g: click waveforms a train with a centre spread picks from.
inline constexpr std::size_t CLICK_VARIANTS = 8;

// Click part of a unit (profile unit entry "clicks"); `is_active` false = no clicks, the unit
// renders exactly as without this group.
struct ClickSettings {
    bool is_active = false;
    double rate_hz = 10.0;       // clicks per second at the start of the unit
    double rate_end_hz = -1.0;   // < 0: constant rate; else geometric glide to this rate
    double jitter = 0.0;         // each interval scattered uniformly by ± this fraction
    std::array<double, MAX_CODA_INTERVALS> coda_intervals_s{};   // used when coda_count > 0
    std::size_t coda_count = 0;
    bool is_coda_repeated = true;   // false: the coda plays once, then the train falls silent
    double centre_hz = 8000.0;      // spectral centroid of a click
    double centre_spread = 0.0;     // N12g: each click's centre drawn within ± this many octaves
    double level_spread_db = 0.0;   // N12g: click and bang each drawn down to this much quieter
    double length_s = 0.0005;       // window length of one click
    std::size_t pulse_count = 1;    // 1 = plain click; more = multipulse
    double pulse_interval_s = 0.004;
    double pulse_decay = 0.5;       // amplitude of each pulse relative to the one before
    double level_db = -12.0;        // peak of a click's first pulse, dB re full scale
    double tone_level = 0.0;        // the unit's tone under the clicks: 0 = clicks only, 1 = full tone
    bool is_rate_from_pitch = false;   // N3 burst pulses: rate = the contour's pitch, not rate_hz
    double body_hz = 0.0;           // N7c: frequency of the click's decaying body; 0 = no body
    double body_decay_s = 0.01;     // N7c: time for the body to fall by 1/e
    double body_level_db = 0.0;     // N7c: body peak against the click's first pulse
    BangSettings bang{};            // N12a
};

class ClickTrain {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    // Schedules clicks of `settings` for `duration_s`; the first click sounds at once.
    void start(const ClickSettings& settings, double duration_s);
    // Burst-pulse mode: the rate for the next interval, in Hz (the voice's pitch, per control tick).
    void set_rate_hz(double rate_hz) { pitch_rate_hz_ = rate_hz; }
    // Adds `samples` samples of the sounding clicks to `output`.
    void render(float* output, int samples);
    // True while clicks may still start or sound.
    [[nodiscard]] bool is_running() const;
    // Diagnostics since prepare(): clicks started, pulses skipped for a full pool.
    [[nodiscard]] std::uint64_t clicks_started() const { return started_; }
    [[nodiscard]] std::uint64_t pulses_dropped() const { return dropped_; }

private:
    struct Pulse {
        int delay = 0;       // samples until the pulse starts
        int position = -1;   // index into the table; -1 = slot free
        float amplitude = 0.0f;
        bool is_body = false;   // N7c: reads the body table
        std::size_t variant = 0;   // N12g: click table to read
    };

    void _build_table(std::size_t variant, double centre_hz);
    void _build_body_table();
    double _next_interval_s();
    void _spawn_click();
    void _add_pulse(int delay, float amplitude, bool is_body, std::size_t variant);
    double _level_draw();
    float _next_sample();

    double sample_rate_ = 48000.0;
    Random random_{0};
    ClickSettings settings_{};
    Bang bang_;
    Random spread_random_{0};   // N12g: own stream, trains without a spread keep their numbers
    std::array<std::array<float, CLICK_TABLE_SAMPLES>, CLICK_VARIANTS> tables_{};
    int table_length_ = 0;
    std::array<float, CLICK_BODY_TABLE_SAMPLES> body_table_{};
    int body_length_ = 0;
    double elapsed_ = 0.0;            // samples since start() (whole numbers)
    double duration_samples_ = 0.0;
    double next_click_ = 0.0;         // sample (since start) of the next click, fractional
    std::size_t coda_index_ = 0;
    double pitch_rate_hz_ = 10.0;
    bool is_scheduling_ = false;
    std::size_t sounding_ = 0;        // occupied pulse slots
    std::uint64_t started_ = 0;
    std::uint64_t dropped_ = 0;
    std::array<Pulse, CLICK_TRAIN_MAX_PULSES> pulses_{};
};

}  // namespace whale_engine
