// Doppler shift of a moving voice: the signal runs through a delay equal to the travel time
// of its path, so a changing path bends the pitch by speed / sound speed. The path is followed
// smoothly; a jump too far to be a movement crossfades to the new delay instead of sweeping the
// pitch. Switched off it passes the signal through unchanged. No allocation after prepare().
#pragma once

#include <cstddef>
#include <vector>

namespace whale_engine {

class Doppler {
public:
    // Reserves the line for the longest path at the slowest sound speed, then resets.
    void prepare(double sample_rate, double max_path_m, double min_sound_speed);
    // Clears the line and takes the current path without a glide.
    void reset();
    // Takes the current path without a glide; only while the line is silent.
    void snap();
    void set_sound_speed(double metres_per_s) { sound_speed_ = metres_per_s; }
    void set_path(double path_m) { target_m_ = path_m; }
    // On and off crossfade between the delayed and the direct signal.
    void set_on(bool is_on);
    float process(float input);

private:
    void _advance_tick();
    void _jump();
    [[nodiscard]] double _path_delay() const;
    [[nodiscard]] double _read(double delay_samples) const;

    double sample_rate_ = 48000.0;
    double sound_speed_ = 343.2;
    double target_m_ = 0.0;
    double position_m_ = 0.0;
    double velocity_ = 0.0;   // m/s, positive = moving away
    bool is_on_ = false;
    int tick_ = 0;
    double delay_ = 0.0;      // samples
    double delay_step_ = 0.0;
    double old_delay_ = 0.0;  // faded out after a jump
    double fade_ = 0.0;       // 1 → 0, weight of old_delay_
    double fade_step_ = 0.0;
    std::vector<float> line_;
    std::size_t write_ = 0;
};

}  // namespace whale_engine
