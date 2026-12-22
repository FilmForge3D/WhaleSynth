// Distance of a voice (synthesis §3, plan E16): one normalised distance 0..1 sets level,
// low-pass cutoff and reverb send together, because in water high frequencies are absorbed
// with range while the diffuse field stays. In air the treble loss follows ISO 9613-1
// instead of the low-pass, and little reaches the reverb. Mono in, mono out, sample by sample;
// parameter changes glide over ~50 ms, so a moving whale does not click. No allocation after
// prepare().
#pragma once

#include <whale_engine/air_absorption.hpp>
#include <whale_engine/medium.hpp>

namespace whale_engine {

// What a distance means for the signal.
struct DistanceParameters {
    double gain = 1.0;         // linear
    double cutoff_hz = 16000.0;   // water only
    double reverb_send = 0.0;  // linear send level into OceanEnvironment
    double path_m = 0.0;       // length of the path behind `distance`
};

// Mapping (all monotonic). Water: level -24 dB over the range, cutoff 16 kHz → 400 Hz
// exponentially, send 0.15 → 0.85, path 100 m → 5 km. Air: level -18 dB, send 0.025 → 0.19,
// path 20 m → 2 km.
[[nodiscard]] DistanceParameters distance_parameters(double distance, Medium medium = Medium::water);

class DistanceModel {
public:
    // Water by default; call before prepare().
    void set_medium(Medium medium) { medium_ = medium; }
    // Air only: absorption and source level of this air (default: sea level).
    void set_air(const AirConditions& air);
    // As set_air, but the level glides there; for an animal that climbs while it sounds.
    void glide_air(const AirConditions& air);
    void prepare(double sample_rate);
    // Clears the filter state and jumps to `distance` without a glide.
    void reset(double distance);
    void set_distance(double distance);
    // Filtered and attenuated dry sample; the send level for this sample is in reverb_send().
    float process(float input);
    [[nodiscard]] double reverb_send() const { return current_.reverb_send; }

private:
    void _update_coefficient();

    Medium medium_ = Medium::water;
    AirAbsorption absorption_{};
    double air_gain_ = 1.0;
    double air_gain_target_ = 1.0;
    double sample_rate_ = 48000.0;
    double smoothing_ = 0.0;
    double distance_ = 0.0;
    double target_ = 0.0;
    DistanceParameters current_{};
    double coefficient_ = 1.0;
    double stage_one_ = 0.0;
    double stage_two_ = 0.0;
};

}  // namespace whale_engine
