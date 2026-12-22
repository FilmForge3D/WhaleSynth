// Coarse control mapping: one fader curve for the levels, straight lines for the rest.
#include <whale_engine/scene_controls.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Level of a dial against its middle: up to `boost_db` at 1, falling to CUT_DB just above 0. The
// lower half is a straight line in dB, so the ear hears an even fade before the dial reaches off.
constexpr double CUT_DB = -36.0;
constexpr double WHALE_BOOST_DB = 6.0;       // with eight animals more would sit in the limiter
constexpr double AMBIENCE_BOOST_DB = 14.0;   // -54 -> -40 dBFS: clearly there, still under the calls (about -23)
constexpr double WIND_BOOST_DB = 14.0;
// Wind of the shipped air profiles (helium, star: -48 dBFS; N21 listening rounds).
constexpr double WIND_MIDDLE_DB = -48.0;
// Wind and gusts grow with the weather; 0.15 is the approved calm default, 0.45 lively.
constexpr double GUST_CALM = 0.15;
constexpr double GUST_STORM = 0.45;
constexpr double WIND_STORM_DB = 10.0;
// Waves over the weather with the ocean's volume in the middle, a straight line in dB: just audible at the low end, clearly under the calls
// (about -23 dBFS) at the top; the breakers come on top of it. Design choice, for H8.
constexpr double WAVES_LOW_DB = -58.0;
constexpr double WAVES_TOP_DB = -34.0;
constexpr double WAVES_BOOST_DB = 8.0;   // less than the ambience's, breakers would drown the calls

double _relative_db(double dial, double boost_db) {
    return dial >= 0.5 ? (dial - 0.5) * 2.0 * boost_db : (0.5 - dial) * 2.0 * CUT_DB;
}

// Straight from 0 at dial 0 through `middle` to `top` at dial 1.
double _through(double dial, double middle, double top) {
    return dial <= 0.5 ? 2.0 * dial * middle : middle + (2.0 * dial - 1.0) * (top - middle);
}

}  // namespace

SceneLevels scene_levels(const SceneControls& controls) {
    const auto dial = [](double value) { return std::clamp(value, 0.0, 1.0); };
    const double whales = dial(controls.whales);
    const double ocean = dial(controls.ocean);
    const double bubbles = dial(controls.bubbles);
    const double wind = dial(controls.wind);
    const double weather = dial(controls.weather);
    SceneLevels levels;
    levels.whale_gain = whales > 0.0 ? std::pow(10.0, _relative_db(whales, WHALE_BOOST_DB) / 20.0) : 0.0;
    const AmbienceSettings approved{};
    levels.ambience.level_db =
        ocean > 0.0 ? approved.level_db + static_cast<float>(_relative_db(ocean, AMBIENCE_BOOST_DB)) : AMBIENCE_SILENT_DB;
    levels.ambience.events_rate_scale = static_cast<float>(_through(bubbles, approved.events_rate_scale, AMBIENCE_BUBBLES_MAX));
    levels.grammar.is_bubbles_on = bubbles > 0.0;
    levels.wind.level_db = wind > 0.0 ? WIND_MIDDLE_DB + _relative_db(wind, WIND_BOOST_DB) + weather * WIND_STORM_DB : WIND_SILENT_DB;
    levels.wind.gust = std::lerp(GUST_CALM, GUST_STORM, weather);
    levels.waves.storm = weather;
    levels.waves.level_db =
        weather > 0.0 && ocean > 0.0 ? std::lerp(WAVES_LOW_DB, WAVES_TOP_DB, weather) + _relative_db(ocean, WAVES_BOOST_DB) : WAVES_SILENT_DB;
    levels.grammar.activity = dial(controls.activity);
    return levels;
}

}  // namespace whale_engine
