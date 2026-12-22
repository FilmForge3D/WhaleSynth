// Path of one voice from the animal to the listener in one medium: distance model → Doppler
// → echoes, plus the reverb send. A voice keeps one per medium, so the delayed sound of the old
// medium rings out after a profile change. No allocation after prepare().
#pragma once

#include <whale_engine/distance_model.hpp>
#include <whale_engine/doppler.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/multipath_echo.hpp>

#include <cstdint>

namespace whale_engine {

// One sample on its way to the stereo placer and to the shared reverb.
struct PropagatedSample {
    float direct = 0.0F;   // with echoes
    float send = 0.0F;
};

class Propagation {
public:
    void prepare(double sample_rate, Medium medium, double distance);
    void set_distance(double distance);
    // Air only: level and absorption of the air up there. The Doppler stage and the echoes keep the
    // sound speed of sea level: it falls by at most 13 %, but a change would bend the pitch.
    void set_altitude(double altitude_m) { altitude_target_m_ = altitude_m; }
    void set_doppler(bool is_on) { doppler_.set_on(is_on); }
    // Air only: level of the late echoes (0 = none, the start value) and factor on the reverb send.
    void set_air_space(double echo, double reverb);
    // First unit after a pause of this path: movement and levels start from their current targets.
    void enter();
    // Moves the echo pattern to the current distance; it jumps, so call it between units only.
    void update_echoes();
    PropagatedSample process(float input);
    // True while sound that went in earlier can still come out.
    [[nodiscard]] bool is_ringing() const { return ringing_samples_ > 0; }

private:
    void _advance_altitude();

    Medium medium_ = Medium::water;
    double distance_ = 0.0;
    DistanceModel model_{};
    Doppler doppler_{};
    MultipathEcho echo_{};
    double echo_level_ = 0.0;     // air only, as the next three
    double echo_target_ = 0.0;
    double reverb_level_ = 1.0;
    double reverb_target_ = 1.0;
    double smoothing_ = 0.0;
    double altitude_m_ = 0.0;
    double altitude_target_m_ = 0.0;
    double altitude_glide_ = 0.0;   // per control tick
    int tick_ = 0;
    std::int64_t longest_delay_ = 0;
    std::int64_t ringing_samples_ = 0;
};

}  // namespace whale_engine
