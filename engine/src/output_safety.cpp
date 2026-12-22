// Output safety: one-pole DC blocker, Butterworth high-pass (SVF), peak limiter with
// instant attack plus a soft clip above a knee that bounds the rest.
#include <whale_engine/output_safety.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double DC_CUTOFF_HZ = 5.0;
constexpr double BUTTERWORTH_QUALITY = 0.7071;
// The limiter keeps peaks at the threshold; the soft clip only rounds what the
// instant-attack follower lets through, so it stays inaudible in normal use.
constexpr double THRESHOLD_DBFS = -3.0;
constexpr double RELEASE_S = 0.15;
// Below this a filter state is a denormal-in-waiting; flush it to zero.
constexpr double DENORMAL_FLOOR = 1e-20;

// Linear up to the knee, then a tanh curve that approaches the ceiling with slope 1 at the
// knee, so quiet material passes untouched and nothing ever exceeds the ceiling.
constexpr double KNEE = 0.5;

double _decibels_to_gain(double decibels) { return std::pow(10.0, decibels / 20.0); }

double _soft_clip(double value, double ceiling) {
    const double magnitude = std::abs(value);
    if (magnitude <= KNEE) return value;
    const double headroom = ceiling - KNEE;
    return std::copysign(KNEE + headroom * std::tanh((magnitude - KNEE) / headroom), value);
}

double _flush(double value) { return std::abs(value) < DENORMAL_FLOOR ? 0.0 : value; }

double _low_cut_hz(LowCut low_cut) {
    switch (low_cut) {
        case LowCut::hz10: return 10.0;
        case LowCut::hz20: return 20.0;
        case LowCut::hz30: return 30.0;
        case LowCut::off: break;
    }
    return 0.0;
}

}  // namespace

void OutputSafety::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    dc_coefficient_ = std::exp(-2.0 * std::numbers::pi * DC_CUTOFF_HZ / sample_rate);
    release_ = std::exp(-1.0 / (RELEASE_S * sample_rate));
    for (auto& filter : low_cut_filters_) filter.prepare(sample_rate);
    set_low_cut(low_cut_);
    reset();
}

void OutputSafety::reset() {
    dc_input_.fill(0.0);
    dc_output_.fill(0.0);
    for (auto& filter : low_cut_filters_) filter.reset();
    envelope_ = 0.0;
}

void OutputSafety::set_low_cut(LowCut low_cut) {
    low_cut_ = low_cut;
    const double cutoff = _low_cut_hz(low_cut);
    for (auto& filter : low_cut_filters_) {
        if (cutoff > 0.0) filter.set(cutoff, BUTTERWORTH_QUALITY);
    }
}

void OutputSafety::process(float& left, float& right) {
    if (!std::isfinite(left) || !std::isfinite(right)) {
        reset();
        left = right = 0.0F;
        return;
    }
    std::array<double, 2> samples{left, right};
    for (std::size_t channel = 0; channel < 2; ++channel) {
        // y[n] = x[n] - x[n-1] + R·y[n-1]
        const double blocked = samples[channel] - dc_input_[channel] + dc_coefficient_ * dc_output_[channel];
        dc_input_[channel] = samples[channel];
        dc_output_[channel] = _flush(blocked);
        samples[channel] = blocked;
        if (low_cut_ != LowCut::off) samples[channel] = low_cut_filters_[channel].process(static_cast<float>(blocked)).high;
        samples[channel] = _flush(samples[channel]);
    }
    const double peak = std::max(std::abs(samples[0]), std::abs(samples[1]));
    envelope_ = _flush(std::max(peak, envelope_ * release_));
    const double threshold = _decibels_to_gain(THRESHOLD_DBFS);
    const double gain = envelope_ > threshold ? threshold / envelope_ : 1.0;
    const double ceiling = _decibels_to_gain(CEILING_DBFS);
    left = static_cast<float>(_soft_clip(samples[0] * gain, ceiling));
    right = static_cast<float>(_soft_clip(samples[1] * gain, ceiling));
}

}  // namespace whale_engine
