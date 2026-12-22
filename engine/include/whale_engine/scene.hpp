// A scene of the autoplayer as plain data: which
// animals sing at which distance, the coarse controls, the two microphones and the seed. Built by
// whale_profiles::load_scene(); SceneEngine plays it. Coarse controls are dial positions 0..1 with
// 0.5 = the approved default sound; scene_controls.hpp turns them into engine values.
#pragma once

#include <whale_engine/medium.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace whale_engine {

// AP3 start values, confirmed or changed at H8.
inline constexpr std::size_t MAX_GROUP_ANIMALS = 4;
inline constexpr std::size_t MAX_SCENE_ANIMALS = 12;

// Dial positions 0..1.
struct SceneControls {
    double whales = 0.5;     // level of all voices; 0 = silent
    double ocean = 0.5;      // level of the water ambience and the waves; 0 = off
    double bubbles = 0.5;    // bubbles in the water; 0 = none, also none from the whales
    double wind = 0.5;       // level of the wind; 0 = off
    double activity = 0.5;   // density of the songs
    double weather = 0.0;    // 0 = calm, 1 = storm: waves, surf, spray, stronger and gustier wind
};

// At or under this trim a microphone's ambience is off.
inline constexpr double AMBIENCE_TRIM_OFF_DB = -60.0;

struct MicrophoneSettings {
    bool is_on = true;
    double ambience_db = 0.0;   // trim of this microphone's ambience, independent of the animals
};

struct MicrophoneMixSettings {
    std::array<MicrophoneSettings, 2> microphones{};   // index = Medium: water = hydrophone, air = air microphone
    double fade_s = 0.6;                               // fade when a microphone or its ambience changes
};

// `count` animals of one species close together.
struct SceneGroup {
    std::string profile;   // profile id
    int count = 1;         // 1..MAX_GROUP_ANIMALS
    double distance = 0.4;   // 0 = at the boat, 1 = far away
    std::uint32_t muted = 0;   // bit per place in the group
};

struct Scene {
    std::string id;
    std::string name;
    std::vector<SceneGroup> groups;
    SceneControls controls{};
    MicrophoneMixSettings microphones{};
    double level_db = 0.0;
    std::uint64_t seed = 1;
    std::string theme;   // AP12 picture theme; empty = none, no effect yet
};

}  // namespace whale_engine
