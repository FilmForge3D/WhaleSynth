// Ocean environment: 8-line FDN (Jot), Hadamard feedback, one-pole damping per line.
#include <whale_engine/ocean_environment.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Delay lengths in ms: mutually prime sample counts at 48 kHz, spread 30–80 ms so the
// echo density builds up within ~100 ms without audible periodicity (Jot / Schlecht).
constexpr std::array<double, FDN_LINES> DELAY_MS = {29.7, 37.1, 41.1, 43.7, 53.0, 59.3, 67.1, 79.9};
// Seed streams of the noise generators and the click process.
constexpr std::uint64_t NOISE_LEFT_STREAM = 11;
constexpr std::uint64_t NOISE_RIGHT_STREAM = 12;
constexpr std::uint64_t CLICK_STREAM = 13;
// A shrimp snap is a sub-millisecond broadband click: decay time constant 0.2 ms.
constexpr double CLICK_DECAY_S = 0.0002;
// Output scaling: sum of 4 lines per channel, normalised.
constexpr double OUTPUT_GAIN = 0.5;

bool _is_prime(std::size_t value) {
    if (value < 2) return false;
    for (std::size_t divisor = 2; divisor * divisor <= value; ++divisor) {
        if (value % divisor == 0) return false;
    }
    return true;
}

// In-place fast Walsh–Hadamard transform of 8 values, normalised to stay energy-preserving.
void _hadamard(std::array<double, FDN_LINES>& values) {
    for (std::size_t width = 1; width < FDN_LINES; width *= 2) {
        for (std::size_t start = 0; start < FDN_LINES; start += 2 * width) {
            for (std::size_t index = start; index < start + width; ++index) {
                const double a = values[index];
                const double b = values[index + width];
                values[index] = a + b;
                values[index + width] = a - b;
            }
        }
    }
    const double scale = 1.0 / std::sqrt(static_cast<double>(FDN_LINES));
    for (double& value : values) value *= scale;
}

}  // namespace

void OceanEnvironment::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    for (std::size_t line = 0; line < FDN_LINES; ++line) {
        auto length = static_cast<std::size_t>(DELAY_MS[line] * sample_rate / 1000.0);
        while (!_is_prime(length)) ++length;
        lines_[line].assign(length, 0.0F);
    }
    noise_.prepare(sample_rate, Random::for_stream(seed, NOISE_LEFT_STREAM).next_bits());
    noise_right_.prepare(sample_rate, Random::for_stream(seed, NOISE_RIGHT_STREAM).next_bits());
    clicks_ = Random::for_stream(seed, CLICK_STREAM);
    reset();
    set(settings_);
}

void OceanEnvironment::reset() {
    for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0F);
    positions_.fill(0);
    damping_state_.fill(0.0);
    click_envelope_ = 0.0;
}

void OceanEnvironment::set(const OceanSettings& settings) {
    settings_ = settings;
    _update_gains();
}

void OceanEnvironment::_update_gains() {
    const double reverb_s = std::max(settings_.reverb_s, 0.05);
    for (std::size_t line = 0; line < FDN_LINES; ++line) {
        // Gain per pass so the loop loses 60 dB in reverb_s: 10^(-3 · delay / RT60).
        const double delay_s = static_cast<double>(lines_[line].size()) / sample_rate_;
        gains_[line] = std::pow(10.0, -3.0 * delay_s / reverb_s);
    }
    const double cutoff = std::min(settings_.damping_hz, 0.45 * sample_rate_);
    damping_coefficient_ = 1.0 - std::exp(-2.0 * std::numbers::pi * cutoff / sample_rate_);
}

float OceanEnvironment::_shrimp() {
    if (settings_.shrimp_rate_per_s > 0.0 && clicks_.uniform() < settings_.shrimp_rate_per_s / sample_rate_) {
        click_envelope_ = settings_.shrimp_level * clicks_.uniform(0.3, 1.0);
    }
    if (click_envelope_ < 1e-6) return 0.0F;
    const double click = click_envelope_ * clicks_.uniform(-1.0, 1.0);
    click_envelope_ *= std::exp(-1.0 / (CLICK_DECAY_S * sample_rate_));
    return static_cast<float>(click);
}

void OceanEnvironment::process(float send, float& left, float& right) {
    std::array<double, FDN_LINES> taps{};
    for (std::size_t line = 0; line < FDN_LINES; ++line) {
        const double out = lines_[line][positions_[line]];
        damping_state_[line] += damping_coefficient_ * (out - damping_state_[line]);
        taps[line] = damping_state_[line] * gains_[line];
    }
    double wet_left = 0.0;
    double wet_right = 0.0;
    for (std::size_t line = 0; line < FDN_LINES; ++line) (line % 2 == 0 ? wet_left : wet_right) += taps[line];
    _hadamard(taps);
    for (std::size_t line = 0; line < FDN_LINES; ++line) {
        lines_[line][positions_[line]] = static_cast<float>(taps[line] + send);
        if (++positions_[line] == lines_[line].size()) positions_[line] = 0;
    }
    const float shrimp = _shrimp();
    float bed_left = 0.0F;
    float bed_right = 0.0F;
    if (settings_.noise_bed > 0.0) {
        const auto bed = static_cast<float>(settings_.noise_bed);
        bed_left = bed * noise_.next_raw(settings_.noise_color);
        bed_right = bed * noise_right_.next_raw(settings_.noise_color);
    }
    left += static_cast<float>(wet_left * OUTPUT_GAIN) + bed_left + shrimp;
    right += static_cast<float>(wet_right * OUTPUT_GAIN) + bed_right + shrimp;
}

}  // namespace whale_engine
