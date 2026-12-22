// Distance model: two one-pole low-passes (12 dB/oct) or the air absorption filter, plus gain;
// parameters glided per sample.
#include <whale_engine/distance_model.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double LEVEL_RANGE_DB = -24.0;
constexpr double NEAR_CUTOFF_HZ = 16000.0;
constexpr double FAR_CUTOFF_HZ = 400.0;
constexpr double NEAR_SEND = 0.15;
constexpr double FAR_SEND = 0.85;
// Air: outdoors hardly anything comes back, so the hall stays thin. Set by listening (N14b: 4 dB
// below the first version); a profile scales it with airReverb.
constexpr double NEAR_AIR_SEND = 0.025;
constexpr double FAR_AIR_SEND = 0.19;
// Air falls off less than water: with -24 dB distant animals were too quiet (N14b, listening).
constexpr double AIR_LEVEL_RANGE_DB = -18.0;
// Metres behind the distance control, spread exponentially. Water: the range the echo geometry
// assumes (multipath_echo.cpp). Air: at 2 km and sea level 1 kHz has lost about 8 dB and 4 kHz
// about 50 dB. The level falls less than the 40 dB of spherical spreading, so the control stays
// usable.
constexpr double NEAR_WATER_PATH_M = 100.0;
constexpr double FAR_WATER_PATH_M = 5000.0;
constexpr double NEAR_AIR_PATH_M = 20.0;
constexpr double FAR_AIR_PATH_M = 2000.0;
constexpr double GLIDE_S = 0.05;
// Recompute the filter coefficient only when the distance moved by more than this.
constexpr double COEFFICIENT_STEP = 1e-4;

}  // namespace

DistanceParameters distance_parameters(double distance, Medium medium) {
    const double d = std::clamp(distance, 0.0, 1.0);
    const double range_db = medium == Medium::air ? AIR_LEVEL_RANGE_DB : LEVEL_RANGE_DB;
    const double gain = std::pow(10.0, range_db * d / 20.0);
    const double cutoff_hz = NEAR_CUTOFF_HZ * std::pow(FAR_CUTOFF_HZ / NEAR_CUTOFF_HZ, d);
    if (medium == Medium::air) {
        return {gain, cutoff_hz, NEAR_AIR_SEND + (FAR_AIR_SEND - NEAR_AIR_SEND) * d,
                NEAR_AIR_PATH_M * std::pow(FAR_AIR_PATH_M / NEAR_AIR_PATH_M, d)};
    }
    return {gain, cutoff_hz, NEAR_SEND + (FAR_SEND - NEAR_SEND) * d,
            NEAR_WATER_PATH_M * std::pow(FAR_WATER_PATH_M / NEAR_WATER_PATH_M, d)};
}

void DistanceModel::set_air(const AirConditions& air) {
    glide_air(air);
    air_gain_ = air_gain_target_;
}

void DistanceModel::glide_air(const AirConditions& air) {
    absorption_.set_air(air);
    air_gain_target_ = std::pow(10.0, thin_air_level_db(air) / 20.0);
}

void DistanceModel::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    smoothing_ = 1.0 - std::exp(-1.0 / (GLIDE_S * sample_rate));
    if (medium_ == Medium::air) absorption_.prepare(sample_rate);
    reset(target_);
}

void DistanceModel::reset(double distance) {
    target_ = distance_ = std::clamp(distance, 0.0, 1.0);
    stage_one_ = stage_two_ = 0.0;
    _update_coefficient();
    if (medium_ == Medium::air) absorption_.reset();
}

void DistanceModel::set_distance(double distance) { target_ = std::clamp(distance, 0.0, 1.0); }

void DistanceModel::_update_coefficient() {
    current_ = distance_parameters(distance_, medium_);
    if (medium_ == Medium::air) return absorption_.set_path(current_.path_m);
    const double cutoff = std::min(current_.cutoff_hz, 0.45 * sample_rate_);
    coefficient_ = 1.0 - std::exp(-2.0 * std::numbers::pi * cutoff / sample_rate_);
}

float DistanceModel::process(float input) {
    if (std::abs(target_ - distance_) > COEFFICIENT_STEP) {
        distance_ += (target_ - distance_) * smoothing_;
        _update_coefficient();
    }
    if (medium_ == Medium::air) {
        air_gain_ += (air_gain_target_ - air_gain_) * smoothing_;
        return static_cast<float>(static_cast<double>(absorption_.process(input)) * current_.gain * air_gain_);
    }
    stage_one_ += coefficient_ * (static_cast<double>(input) - stage_one_);
    stage_two_ += coefficient_ * (stage_one_ - stage_two_);
    return static_cast<float>(stage_two_ * current_.gain);
}

}  // namespace whale_engine
