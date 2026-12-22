// Air absorption filter: frequency-sampling FIR design, direct convolution.
#include <whale_engine/air_absorption.hpp>

#include <whale_engine/control_clock.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Half the filter length: 96 samples at 48 kHz, a design grid of about 250 Hz. With 64 the filter
// misses the norm by up to 6 dB at 2 km (losses of 40 to 50 dB), with 96 by 0.8 dB at most;
// medium_tests.cpp checks it.
constexpr double HALF_LENGTH_S = 96.0 / 48000.0;
// A path change below this share keeps the filter: it moves a loss of 40 dB by 0.2 dB, and a
// moving whale then needs some ten designs per second instead of 1500.
constexpr double REDESIGN_SHARE = 0.005;
// Products summed side by side, so the compiler can use vector instructions: adding floats in
// one chain must keep its order and stays scalar.
constexpr std::size_t LANES = 8;

}  // namespace

void AirAbsorption::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    half_ = static_cast<std::size_t>(std::max(8.0, std::round(HALF_LENGTH_S * sample_rate)));
    const std::size_t length = 2 * half_ + 1;
    absorption_db_.assign(half_ + 1, 0.0);
    magnitudes_.assign(half_ + 1, 1.0);
    const std::size_t padded = (length + LANES - 1) / LANES * LANES;
    taps_.assign(padded, 0.0F);
    history_.assign(length + padded, 0.0F);
    cosines_.resize(length);
    for (std::size_t index = 0; index < length; ++index) {
        cosines_[index] = std::cos(2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(length));
    }
    _measure_air();
    reset();
}

void AirAbsorption::reset() {
    std::fill(history_.begin(), history_.end(), 0.0F);
    write_ = 0;
    silent_samples_ = cosines_.size();
    tick_ = 0;
    _design();
}

void AirAbsorption::set_path(double path_m) {
    path_m_ = path_m;
    is_stale_ = is_stale_ || std::abs(path_m - designed_path_m_) > REDESIGN_SHARE * designed_path_m_;
}

void AirAbsorption::set_air(const AirConditions& air) {
    air_ = air;
    _measure_air();
    is_stale_ = true;
}

void AirAbsorption::_measure_air() {
    const double step_hz = sample_rate_ / static_cast<double>(2 * half_ + 1);
    for (std::size_t bin = 0; bin < absorption_db_.size(); ++bin) {
        absorption_db_[bin] = air_absorption_db_per_m(static_cast<double>(bin) * step_hz, air_);
    }
}

void AirAbsorption::_design() {
    for (std::size_t bin = 0; bin < magnitudes_.size(); ++bin) {
        magnitudes_[bin] = std::pow(10.0, -absorption_db_[bin] * path_m_ / 20.0);
    }
    // Inverse DFT of a real, symmetric spectrum; `phase` is bin · tap modulo the length.
    const std::size_t length = cosines_.size();
    for (std::size_t tap = 0; tap <= half_; ++tap) {
        double sum = 0.5 * magnitudes_[0];
        std::size_t phase = 0;
        for (std::size_t bin = 1; bin < magnitudes_.size(); ++bin) {
            phase += tap;
            if (phase >= length) phase -= length;
            sum += magnitudes_[bin] * cosines_[phase];
        }
        taps_[half_ - tap] = taps_[half_ + tap] = static_cast<float>(2.0 * sum / static_cast<double>(length));
    }
    designed_path_m_ = path_m_;
    is_stale_ = false;
}

float AirAbsorption::process(float input) {
    if (tick_ == 0 && is_stale_) _design();
    tick_ = (tick_ + 1) % CONTROL_BLOCK_SIZE;
    const std::size_t length = cosines_.size();
    history_[write_] = history_[write_ + length] = input;
    if (++write_ == length) write_ = 0;
    silent_samples_ = input == 0.0F ? silent_samples_ + 1 : 0;
    if (silent_samples_ >= length) return 0.0F;
    const float* window = history_.data() + write_;
    std::array<float, LANES> sums{};
    for (std::size_t first = 0; first < taps_.size(); first += LANES) {
        for (std::size_t lane = 0; lane < LANES; ++lane) sums[lane] += taps_[first + lane] * window[first + lane];
    }
    float output = 0.0F;
    for (const float sum : sums) output += sum;
    return output;
}

}  // namespace whale_engine
