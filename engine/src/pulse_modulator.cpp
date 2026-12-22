// PulseModulator implementation.
#include <whale_engine/pulse_modulator.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Shape 1 raises the raised cosine to the 16th power: pulse width ≈ 1/6 of the period.
constexpr double NARROW_PULSE_EXPONENT = 16.0;

double _exponent(double shape) {
    return 1.0 + std::clamp(shape, 0.0, MAX_PULSE_SHAPE) * (NARROW_PULSE_EXPONENT - 1.0);
}

}  // namespace

double pulse_shape(double phase, double shape) {
    const double raised = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * phase);
    return std::pow(raised, _exponent(shape));
}

void PulseModulator::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    phase_ = 0.0;
    start_rate_hz_ = 0.0;
    end_rate_hz_ = 0.0;
    exponent_ = 1.0;
    depth_ = 0.0;
    block_samples_ = 1;
    block_position_ = 0;
}

void PulseModulator::reset_rate(double rate_hz) {
    start_rate_hz_ = rate_hz;
    end_rate_hz_ = rate_hz;
    phase_ = 0.0;
}

void PulseModulator::align_to(const PulseModulator& other) {
    if (other.depth_ > 0.0) phase_ = other.phase_;   // at depth 0 the other's cycle stands still
}

void PulseModulator::set_spread(double spread_db) { spread_db_ = std::max(spread_db, 0.0); }

void PulseModulator::seed_spread(std::uint64_t seed) {
    spread_random_ = Random(seed);
    pulse_level_ = 1.0;
}

void PulseModulator::set_block(const PulseSettings& settings, int samples) {
    start_rate_hz_ = end_rate_hz_;
    end_rate_hz_ = std::max(settings.rate_hz, 0.0);
    exponent_ = _exponent(settings.shape);
    depth_ = end_rate_hz_ > 0.0 ? std::clamp(settings.depth, 0.0, 1.0) : 0.0;
    block_samples_ = std::max(samples, 1);
    block_position_ = 0;
}

void PulseModulator::apply(float* signal, int samples) {
    if (depth_ == 0.0) {
        block_position_ += samples;
        return;
    }
    const double rate_step = (end_rate_hz_ - start_rate_hz_) / block_samples_;
    for (int sample = 0; sample < samples; ++sample) {
        const int position = block_position_ + sample + 1;
        phase_ += (start_rate_hz_ + rate_step * position) / sample_rate_;
        if (phase_ >= 1.0) {
            phase_ -= std::floor(phase_);
            // The new level starts at the quiet point, where the pulse is zero: no step.
            pulse_level_ = spread_db_ > 0.0 ? std::pow(10.0, -spread_db_ * spread_random_.uniform() / 20.0) : 1.0;
        }
        const double raised = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * phase_);
        const double gain = 1.0 - depth_ * (1.0 - pulse_level_ * std::pow(raised, exponent_));
        signal[sample] *= static_cast<float>(gain);
    }
    block_position_ += samples;
}

}  // namespace whale_engine
