// The boat's two microphones as mixing buses: the hydrophone hears the voices in the
// water, the ocean ambience and the dull rumble of the waves, the air microphone the voices in the
// air, the wind and the waves from above. Surf and spray need both microphones: the air one alone
// hangs in the upper atmosphere. Voices add
// into the bus of their medium; each bus has its own reverb, its ambience with its own trim,
// and a switch. Every change fades linearly. A switched-off microphone keeps running silently, so
// the song goes on underneath and the output stays independent of the block size.
// No allocation after prepare().
#pragma once

#include <whale_engine/ambience.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/ocean_environment.hpp>
#include <whale_engine/scene.hpp>
#include <whale_engine/waves.hpp>
#include <whale_engine/wind.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace whale_engine {

// Where the voices of one medium add their sound.
struct VoiceBus {
    float* left = nullptr;
    float* right = nullptr;
    float* send = nullptr;   // to the bus's reverb
};

class MicrophoneMix {
public:
    // `max_block` is the longest begin(); settings given before prepare() apply without a fade.
    void prepare(double sample_rate, std::uint64_t seed, int max_block);
    void set(const MicrophoneMixSettings& settings);
    // Ambience behind the microphones.
    void set_atmosphere(const AmbienceSettings& ambience, const WindSettings& wind, const WaveSettings& waves = {});
    // Decay time of the reverb of `medium`; call it in small steps, it follows at once.
    void set_reverb(Medium medium, double seconds);

    // Clears both buses for the next `samples` samples.
    void begin(int samples);
    [[nodiscard]] VoiceBus bus(Medium medium);
    // Adds reverb and ambience and writes (overwrites) both microphones to left/right.
    void finish(float* left, float* right, int samples);

private:
    // Linear ramp per sample that ends exactly on its target.
    struct Fade {
        double value = 1.0;
        double target = 1.0;
        double step = 0.0;
        void aim(double new_target, double samples);
        double next();
    };
    struct Channel {
        std::vector<float> left;
        std::vector<float> right;
        std::vector<float> send;
        std::vector<float> ambience_left;
        std::vector<float> ambience_right;
        OceanEnvironment reverb{};
        double reverb_s = 0.0;
        Fade microphone{};   // switch
        Fade ambience{};     // trim
    };

    void _aim(double fade_samples);

    double sample_rate_ = 48000.0;
    bool is_prepared_ = false;
    MicrophoneMixSettings settings_{};
    std::array<Channel, 2> channels_{};   // index = Medium
    Ambience ambience_{};
    Wind wind_{};
    Waves waves_{};
    std::vector<float> surf_left_;
    std::vector<float> surf_right_;
};

}  // namespace whale_engine
