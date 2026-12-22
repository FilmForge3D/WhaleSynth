// Propagation: the voice environment of one medium in series.
#include <whale_engine/propagation.hpp>

#include <whale_engine/control_clock.hpp>

#include <cmath>

namespace whale_engine {

namespace {

// Longest echo of multipath_for_distance per medium plus margin.
constexpr double MAX_WATER_ECHO_S = 0.3;
constexpr double MAX_AIR_ECHO_S = 2.0;
// Covers the filters' own length and the echo's drift.
constexpr double TAIL_MARGIN_S = 0.1;
// Echo and reverb level glide, so a new profile does not click in the old one's tail.
constexpr double LEVEL_GLIDE_S = 0.05;
// Slower, because the whole air filter follows; the last metres are inaudible (10 m = 0.01 dB).
constexpr double ALTITUDE_GLIDE_S = 0.2;
constexpr double ALTITUDE_STEP_M = 10.0;

}  // namespace

void Propagation::prepare(double sample_rate, Medium medium, double distance) {
    medium_ = medium;
    distance_ = distance;
    const bool is_air = medium == Medium::air;
    const double echo_s = is_air ? MAX_AIR_ECHO_S : MAX_WATER_ECHO_S;
    const double sound_speed = is_air ? air_sound_speed(AirConditions{}) : WATER_SOUND_SPEED;
    const double longest_path_m = distance_parameters(1.0, medium).path_m;
    smoothing_ = 1.0 - std::exp(-1.0 / (LEVEL_GLIDE_S * sample_rate));
    altitude_m_ = altitude_target_m_;
    model_.set_medium(medium);
    if (is_air) model_.set_air(air_at_altitude(altitude_m_));   // before prepare(), which designs the filter
    model_.prepare(sample_rate);
    model_.reset(distance);
    altitude_glide_ = 1.0 - std::exp(-control_block_seconds(sample_rate) / ALTITUDE_GLIDE_S);
    tick_ = 0;
    doppler_.set_sound_speed(sound_speed);
    doppler_.set_path(distance_parameters(distance, medium).path_m);
    doppler_.prepare(sample_rate, longest_path_m, sound_speed);
    echo_.prepare(sample_rate, echo_s);
    update_echoes();
    longest_delay_ = std::llround((longest_path_m / sound_speed + echo_s + TAIL_MARGIN_S) * sample_rate);
    ringing_samples_ = 0;
}

void Propagation::set_distance(double distance) {
    distance_ = distance;
    model_.set_distance(distance);
    doppler_.set_path(distance_parameters(distance, medium_).path_m);
}

void Propagation::set_air_space(double echo, double reverb) {
    echo_target_ = echo;
    reverb_target_ = reverb;
}

void Propagation::enter() {
    if (is_ringing()) return;
    doppler_.snap();
    echo_level_ = echo_target_;
    reverb_level_ = reverb_target_;
    if (medium_ != Medium::air || altitude_m_ == altitude_target_m_) return;
    altitude_m_ = altitude_target_m_;
    model_.set_air(air_at_altitude(altitude_m_));
}

void Propagation::_advance_altitude() {
    const double distance_m = altitude_target_m_ - altitude_m_;
    if (std::abs(distance_m) < ALTITUDE_STEP_M) return;
    altitude_m_ += altitude_glide_ * distance_m;
    model_.glide_air(air_at_altitude(altitude_m_));
}

void Propagation::update_echoes() { echo_.set(multipath_for_distance(distance_, medium_)); }

PropagatedSample Propagation::process(float input) {
    if (tick_ == 0 && medium_ == Medium::air) _advance_altitude();
    tick_ = (tick_ + 1) % CONTROL_BLOCK_SIZE;
    if (input != 0.0F) {
        ringing_samples_ = longest_delay_;
    } else if (ringing_samples_ > 0) {
        --ringing_samples_;
    }
    const float dry = doppler_.process(model_.process(input));
    const float with_echoes = echo_.process(dry);
    if (medium_ == Medium::water) return {with_echoes, static_cast<float>(dry * model_.reverb_send())};
    echo_level_ += smoothing_ * (echo_target_ - echo_level_);
    reverb_level_ += smoothing_ * (reverb_target_ - reverb_level_);
    // In air the direct path has no drift, so the difference is the echoes alone.
    return {static_cast<float>(dry + echo_level_ * (with_echoes - dry)),
            static_cast<float>(dry * model_.reverb_send() * reverb_level_)};
}

}  // namespace whale_engine
