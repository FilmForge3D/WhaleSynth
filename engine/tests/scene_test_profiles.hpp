// Helpers of the scene tests: small synthetic profiles and a stereo render of a tick-based block loop.
#pragma once

#include <whale_engine/profile.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace whale_engine::test {

// A species with tone calls of `call_s` seconds in phrases of three, short gaps, dense song.
inline Profile scene_profile(const std::string& id, double base_hz, Medium medium = Medium::water, double call_s = 1.0) {
    Profile profile;
    profile.id = id;
    profile.species.pitch_range_hz = {20.0, 5000.0};
    ProfileUnit unit;
    unit.id = "tone";
    unit.unit.contour.base_hz = base_hz;
    unit.unit.contour.duration_s = call_s;
    unit.unit.envelope.attack_s = 0.05;
    unit.unit.envelope.release_s = 0.1;
    profile.units.push_back(unit);
    profile.phrases = {{"p", {0, 0, 0}, {0.1, 0.3}}};
    profile.themes = {{"A", 0, 1, 2}};
    profile.song.order = {0};
    profile.song.pause_s = {0.5, 1.5};
    profile.environment.medium = medium;
    profile.environment.reverb_s = 3.0;
    return profile;
}

struct Stereo {
    std::vector<float> left;
    std::vector<float> right;
    bool operator==(const Stereo&) const = default;
};

// Renders `seconds` from anything with render(left, right, samples) in blocks of `block`.
template <typename Engine>
Stereo render_stereo(Engine& engine, double seconds, int block) {
    const auto samples = static_cast<std::size_t>(seconds * 48000.0);
    Stereo output{std::vector<float>(samples), std::vector<float>(samples)};
    for (std::size_t done = 0; done < samples;) {
        const auto count = std::min(static_cast<std::size_t>(block), samples - done);
        engine.render(output.left.data() + done, output.right.data() + done, static_cast<int>(count));
        done += count;
    }
    return output;
}

inline double largest_step(const std::vector<float>& signal) {
    double largest = 0.0;
    for (std::size_t index = 1; index < signal.size(); ++index) {
        largest = std::max(largest, static_cast<double>(std::abs(signal[index] - signal[index - 1])));
    }
    return largest;
}

}  // namespace whale_engine::test
