// Multipath propagation (synthesis §3, plan E16): besides the direct path, sound reaches the
// listener reflected off the surface (phase-inverted, since water→air is a pressure-release
// boundary) and off the bottom, plus weaker multiple reflections; 2–4 echoes in total. The
// direct path's delay drifts slowly, which gives a slight Doppler shift as the whale moves.
// Mono in, mono out; one delay line sized in prepare(), no allocation afterwards.
#pragma once

#include <whale_engine/medium.hpp>

#include <array>
#include <cstddef>
#include <vector>

namespace whale_engine {

inline constexpr std::size_t MAX_ECHOES = 4;

// One reflection: delay relative to the direct path and linear gain (negative = inverted).
struct Echo {
    double delay_s = 0.0;
    double gain = 0.0;
};

struct MultipathSettings {
    std::array<Echo, MAX_ECHOES> echoes{};
    std::size_t echo_count = 0;
    double drift_depth_s = 0.0;   // peak deviation of the direct path's delay
    double drift_rate_hz = 0.05;  // slow, so the pitch shift stays below a few cents
};

// Echo pattern for a distance 0..1: surface echo (inverted) and bottom echo always, then
// one or two multiple reflections as the distance grows; delays shrink and gains approach
// the direct path with range, as path differences shrink relative to the path length.
// Air: two late, faint echoes off distant slopes, the same at every distance;
// Propagation scales them with the profile's airEcho.
[[nodiscard]] MultipathSettings multipath_for_distance(double distance, Medium medium = Medium::water);

class MultipathEcho {
public:
    // Reserves the delay line for the longest echo plus drift (max_delay_s).
    void prepare(double sample_rate, double max_delay_s = 0.5);
    void reset();
    // Takes effect immediately; call between units or with small changes.
    void set(const MultipathSettings& settings);
    float process(float input);

private:
    [[nodiscard]] double _read(double delay_samples) const;

    double sample_rate_ = 48000.0;
    MultipathSettings settings_{};
    std::vector<float> line_;
    std::size_t write_ = 0;
    double drift_phase_ = 0.0;
    double drift_base_samples_ = 0.0;
};

}  // namespace whale_engine
