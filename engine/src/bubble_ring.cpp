// Shaping of one bubble ring; the values are the T9c parameters of ocean.py.
#include <whale_engine/bubble_ring.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double ONSET_TIME_CONSTANT_S = 1e-4;
constexpr double TEMPLATE_TIME_CONSTANTS = 8.0;   // the ring is cut after 8 time constants or 0.4 s
constexpr double TEMPLATE_MAX_S = 0.4;
constexpr double TEMPLATE_FREQUENCY_LIMIT_OF_RATE = 0.45;
constexpr double AMPLITUDE_WINDOW_MIN_S = 0.001;   // level reference: mean power over >= 1 ms, one period

}  // namespace

ShapedBubble shape_bubble(double frequency_hz, double quality, double level_db, double sample_rate) {
    const double rate = sample_rate;
    const double template_hz = std::min(frequency_hz, TEMPLATE_FREQUENCY_LIMIT_OF_RATE * rate);
    const double time_constant = quality / (std::numbers::pi * template_hz);
    ShapedBubble shaped;
    shaped.length = std::max(8, std::min(static_cast<int>(TEMPLATE_TIME_CONSTANTS * time_constant * rate), static_cast<int>(TEMPLATE_MAX_S * rate)));
    BubbleRing& ring = shaped.ring;
    ring.rotation_sine = std::sin(2.0 * std::numbers::pi * template_hz / rate);
    ring.rotation_cosine = std::cos(2.0 * std::numbers::pi * template_hz / rate);
    ring.decay_step = std::exp(-1.0 / (time_constant * rate));
    ring.onset_step = std::exp(-1.0 / (ONSET_TIME_CONSTANT_S * rate));
    const int window = std::min(shaped.length, std::max(static_cast<int>(AMPLITUDE_WINDOW_MIN_S * rate), static_cast<int>(rate / frequency_hz)));
    BubbleRing probe = ring;
    double power_sum = 0.0;
    for (int index = 0; index < window; ++index) {
        const double value = probe.next();
        power_sum += value * value;
    }
    const double mean_power = std::max(power_sum / window, 1e-12);
    shaped.amplitude = std::sqrt(std::pow(10.0, level_db / 10.0) / mean_power);
    return shaped;
}

}  // namespace whale_engine
