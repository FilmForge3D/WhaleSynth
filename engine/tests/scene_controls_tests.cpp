// Coarse controls: the middle is the approved sound, 0 is off, and each control moves its own
// engine values and nothing else, except that the weather also blows the wind and the ocean's volume
// carries the waves.
#include <whale_engine/scene_controls.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>

namespace {

using namespace whale_engine;

// Every engine value the controls reach, in groups: whales, ocean, bubbles, wind, activity, weather.
std::array<std::array<double, 2>, 6> _values(const SceneControls& controls) {
    const SceneLevels levels = scene_levels(controls);
    return {{{levels.whale_gain, 0.0},
             {levels.ambience.level_db, levels.ambience.background_level_db},
             {levels.ambience.events_rate_scale, levels.grammar.is_bubbles_on ? 1.0 : 0.0},
             {levels.wind.level_db, levels.wind.gust},
             {levels.grammar.activity, 0.0},
             {levels.waves.level_db, levels.waves.storm}}};
}

constexpr std::array<double SceneControls::*, 6> DIALS = {&SceneControls::whales, &SceneControls::ocean, &SceneControls::bubbles,
                                                         &SceneControls::wind, &SceneControls::activity, &SceneControls::weather};

}  // namespace

TEST_CASE("the middle of every coarse control is the approved default", "[scene_controls]") {
    const SceneLevels levels = scene_levels(SceneControls{});
    CHECK(levels.whale_gain == 1.0);
    CHECK(levels.ambience.level_db == AmbienceSettings{}.level_db);
    CHECK(levels.ambience.events_rate_scale == AmbienceSettings{}.events_rate_scale);
    CHECK(levels.wind.level_db == -48.0);
    CHECK(levels.wind.gust == Catch::Approx(WindSettings{}.gust));
    CHECK(levels.grammar.activity == GrammarControls{}.activity);
    CHECK(levels.grammar.is_bubbles_on);
    CHECK(levels.waves.level_db == WAVES_SILENT_DB);   // calm by default
}

TEST_CASE("each coarse control moves its own values upwards and no others", "[scene_controls]") {
    const auto neutral = _values(SceneControls{});
    for (std::size_t dial = 0; dial < DIALS.size(); ++dial) {
        double previous = -1000.0;
        for (const double position : {0.0, 0.1, 0.3, 0.7, 1.0}) {
            SceneControls controls;
            controls.*DIALS[dial] = position;
            const auto values = _values(controls);
            for (std::size_t other = 0; other < DIALS.size(); ++other) {
                const bool is_weather_on_wind = DIALS[dial] == &SceneControls::weather && DIALS[other] == &SceneControls::wind;
                if (other != dial && !is_weather_on_wind) CHECK(values[other] == neutral[other]);
            }
            CHECK(values[dial][0] > previous);
            previous = values[dial][0];
        }
    }
}

TEST_CASE("the weather brings waves and wind, their volumes stay with ocean and wind", "[scene_controls]") {
    const auto at = [](double ocean, double wind) { return scene_levels({.ocean = ocean, .wind = wind, .weather = 1.0}); };
    const SceneLevels calm = scene_levels(SceneControls{}), storm = at(0.5, 0.5);
    CHECK(storm.wind.level_db > calm.wind.level_db + 6.0);
    CHECK(storm.wind.gust > calm.wind.gust);
    CHECK(at(1.0, 0.5).waves.level_db > storm.waves.level_db);
    CHECK(at(0.0, 0.5).waves.level_db == WAVES_SILENT_DB);
    CHECK(at(0.5, 0.0).wind.level_db == WIND_SILENT_DB);
    CHECK(at(0.5, 0.0).waves.level_db == storm.waves.level_db);
}

TEST_CASE("coarse controls at 0 switch their sound off", "[scene_controls]") {
    const SceneLevels levels = scene_levels({0.0, 0.0, 0.0, 0.0, 0.0});
    CHECK(levels.whale_gain == 0.0);
    CHECK(levels.ambience.level_db == AMBIENCE_SILENT_DB);
    CHECK(levels.ambience.events_rate_scale == 0.0F);
    CHECK_FALSE(levels.grammar.is_bubbles_on);
    CHECK(levels.wind.level_db == WIND_SILENT_DB);
}
