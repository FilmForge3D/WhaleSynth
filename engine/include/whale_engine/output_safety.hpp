// Last stage before the host: DC blocker at 5 Hz, optional low cut at
// 10/20/30 Hz (default off; protects small speakers from infrasonic blue whale energy),
// a soft limiter whose ceiling of -1 dBFS holds even at +20 dB overdrive, and protection
// against denormals and NaN (a non-finite input resets the stage and outputs silence).
// Stereo, sample by sample, no allocation.
#pragma once

#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

enum class LowCut : std::uint8_t { off, hz10, hz20, hz30 };

inline constexpr double CEILING_DBFS = -1.0;

class OutputSafety {
public:
    void prepare(double sample_rate);
    void reset();
    void set_low_cut(LowCut low_cut);
    void process(float& left, float& right);

private:
    double sample_rate_ = 48000.0;
    double dc_coefficient_ = 0.0;
    double release_ = 0.0;
    LowCut low_cut_ = LowCut::off;
    std::array<double, 2> dc_input_{};
    std::array<double, 2> dc_output_{};
    std::array<StateVariableFilter, 2> low_cut_filters_{};
    double envelope_ = 0.0;
};

}  // namespace whale_engine
