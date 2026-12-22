// Turns the autoplayer's coarse controls into engine values. Dial 0.5 is the sound
// approved in the listening rounds (for the weather it is 0, calm), 0 is off, 1 the top end; docs/autoplayer-struktur.md has the
// table. Whales, ocean and wind are
// volumes; weather, bubbles and activity say what happens.
#pragma once

#include <whale_engine/ambience.hpp>
#include <whale_engine/scene.hpp>
#include <whale_engine/song_grammar.hpp>
#include <whale_engine/waves.hpp>
#include <whale_engine/wind.hpp>

namespace whale_engine {

struct SceneLevels {
    double whale_gain = 1.0;       // linear, on every voice (dry and reverb send)
    AmbienceSettings ambience{};
    WindSettings wind{};
    WaveSettings waves{};
    GrammarControls grammar{};     // activity and the whales' own bubbles
};

// Engine values for dial positions `controls` (clamped to 0..1).
SceneLevels scene_levels(const SceneControls& controls);

}  // namespace whale_engine
