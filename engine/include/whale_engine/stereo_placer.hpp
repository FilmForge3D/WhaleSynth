// Places a mono voice in the stereo field (synthesis §3, plan E16): equal-power panorama
// plus an interaural time difference that delays the far channel by up to 0.6 ms. Pan
// changes glide over ~50 ms. Delay lines sized in prepare(), no allocation afterwards.
#pragma once

#include <cstddef>
#include <vector>

namespace whale_engine {

// Largest time difference between the ears for a source at the side (head width ≈ 20 cm).
inline constexpr double MAX_INTERAURAL_DELAY_S = 0.0006;

class StereoPlacer {
public:
    void prepare(double sample_rate);
    // Clears the delay lines and jumps to `pan` without a glide.
    void reset(double pan);
    // -1 = left, 0 = centre, 1 = right.
    void set_pan(double pan);
    void process(float input, float& left, float& right);

private:
    void _update_gains();
    [[nodiscard]] double _read(double delay_samples) const;

    double sample_rate_ = 48000.0;
    double smoothing_ = 0.0;
    double pan_ = 0.0;
    double target_ = 0.0;
    double left_gain_ = 0.0;
    double right_gain_ = 0.0;
    std::vector<float> line_;
    std::size_t write_ = 0;
};

}  // namespace whale_engine
