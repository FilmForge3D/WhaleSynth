// Filter for the treble loss of a path through air: a linear-phase FIR whose response
// follows ISO 9613-1 at every design frequency. The loss grows with about the square of the
// frequency, which no small recursive low-pass matches. An audible change of the path
// redesigns the filter, at most once per control block. No allocation after prepare().
#pragma once

#include <whale_engine/medium.hpp>

#include <cstddef>
#include <vector>

namespace whale_engine {

class AirAbsorption {
public:
    void prepare(double sample_rate);
    // Clears the signal history and applies the path at once.
    void reset();
    void set_path(double path_m);
    void set_air(const AirConditions& air);
    float process(float input);

private:
    void _measure_air();
    void _design();

    double sample_rate_ = 48000.0;
    double path_m_ = 0.0;
    double designed_path_m_ = 0.0;   // of the current taps
    AirConditions air_{};
    bool is_stale_ = false;
    int tick_ = 0;
    std::size_t half_ = 0;                // the filter has 2 · half_ + 1 taps
    std::vector<double> absorption_db_;   // per metre, at each design frequency
    std::vector<double> magnitudes_;
    std::vector<double> cosines_;         // one period over the filter length
    std::vector<float> taps_;             // whole filter, padded with zeros to full lanes
    std::vector<float> history_;          // written twice, so the newest window is contiguous
    std::size_t write_ = 0;
    std::size_t silent_samples_ = 0;      // zeros in a row at the input
};

}  // namespace whale_engine
