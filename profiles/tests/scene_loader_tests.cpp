// Scene loader: the shipped scenes load, broken scenes are refused with path and expected
// range, and every shipped profile stands on a shelf.
#include <whale_profiles/profile_loader.hpp>
#include <whale_profiles/scene_loader.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <set>
#include <string>

namespace {

using Catch::Matchers::ContainsSubstring;

// A valid scene in which `from` is replaced by `to`.
std::string _scene(const std::string& from = "", const std::string& to = "") {
    std::string text = R"({"schemaVersion": 1, "id": "s", "name": "S", "seed": 5, "levelDb": -3, "theme": "stars",
      "groups": [{"profile": "humpback", "count": 2, "distance": 0.4}, {"profile": "helium", "count": 1, "distance": 0.2}],
      "controls": {"whales": 0.6, "ocean": 0.2, "bubbles": 0, "wind": 1, "activity": 0.3},
      "microphones": {"fadeS": 1.5, "water": {"on": false, "ambienceDb": -12}, "air": {"on": true}}})";
    if (!from.empty()) text.replace(text.find(from), from.size(), to);
    return text;
}

std::string _error(const std::string& from, const std::string& to) {
    const auto result = whale_profiles::load_scene(_scene(from, to), "s.json");
    CHECK_FALSE(result.scene.has_value());
    return result.error;
}

}  // namespace

TEST_CASE("a valid scene is read completely", "[scene]") {
    const auto result = whale_profiles::load_scene(_scene());
    INFO(result.error);
    REQUIRE(result.scene.has_value());
    const auto& scene = *result.scene;
    CHECK(scene.id == "s");
    CHECK(scene.seed == 5);
    CHECK(scene.level_db == -3.0);
    CHECK(scene.theme == "stars");
    REQUIRE(scene.groups.size() == 2);
    CHECK(scene.groups[0].profile == "humpback");
    CHECK(scene.groups[0].count == 2);
    CHECK(scene.groups[1].distance == 0.2);
    CHECK(scene.controls.whales == 0.6);
    CHECK(scene.controls.activity == 0.3);
    CHECK(scene.microphones.fade_s == 1.5);
    CHECK_FALSE(scene.microphones.microphones[0].is_on);
    CHECK(scene.microphones.microphones[0].ambience_db == -12.0);
    CHECK(scene.microphones.microphones[1].is_on);
    CHECK(scene.microphones.microphones[1].ambience_db == 0.0);
}

TEST_CASE("a written scene reads back the same", "[scene]") {
    auto scene = *whale_profiles::load_scene(_scene("\"count\": 2", "\"count\": 3, \"muted\": [0, 2]")).scene;
    CHECK(scene.groups[0].muted == 0b101U);
    scene.name = "Wal \"Größe\" 1";
    scene.groups[0].distance = 1.0 / 3.0;
    scene.controls.weather = 0.1 + 0.2;
    const std::string text = whale_profiles::write_scene(scene);
    const auto result = whale_profiles::load_scene(text);
    INFO(result.error);
    REQUIRE(result.scene.has_value());
    CHECK(result.scene->name == scene.name);
    CHECK(result.scene->theme == "stars");
    CHECK(result.scene->groups[0].distance == scene.groups[0].distance);   // to the last bit
    CHECK(result.scene->groups[0].muted == scene.groups[0].muted);
    CHECK(result.scene->controls.weather == scene.controls.weather);
    CHECK(whale_profiles::write_scene(*result.scene) == text);
}

TEST_CASE("broken scenes are refused with path and expected range", "[scene]") {
    CHECK_THAT(_error("\"schemaVersion\": 1", "\"schemaVersion\": 2"), ContainsSubstring("s.json: schemaVersion: expected 1"));
    CHECK_THAT(_error("\"count\": 2", "\"count\": 5"), ContainsSubstring("groups[0].count: expected 1 to 4, got 5"));
    CHECK_THAT(_error("\"count\": 2", "\"count\": 1.5"), ContainsSubstring("groups[0].count: expected a whole number"));
    CHECK_THAT(_error("\"helium\"", "\"unicorn\""), ContainsSubstring("groups[1].profile: unknown profile \"unicorn\""));
    CHECK_THAT(_error("\"distance\": 0.2", "\"distance\": 1.2"), ContainsSubstring("groups[1].distance: expected 0 to 1, got 1.2"));
    CHECK_THAT(_error("\"wind\": 1", "\"wind\": 2"), ContainsSubstring("controls.wind: expected 0 to 1, got 2"));
    CHECK_THAT(_error("\"wind\": 1", "\"weather\": -1"), ContainsSubstring("controls.weather: expected 0 to 1, got -1"));
    CHECK_THAT(_error("\"count\": 2", "\"count\": 2, \"muted\": [2]"), ContainsSubstring("groups[0].muted: expected places 0 to 1"));
    CHECK_THAT(_error("\"on\": false", "\"on\": 0"), ContainsSubstring("microphones.water.on: expected true or false"));
    CHECK_THAT(_error("-12", "-90"), ContainsSubstring("microphones.water.ambienceDb: expected -60 to 12, got -90"));
    CHECK_THAT(_error("{\"profile\": \"humpback\", \"count\": 2, \"distance\": 0.4}",
                      "{\"profile\": \"humpback\", \"count\": 4}, {\"profile\": \"blue\", \"count\": 4}, {\"profile\": \"orca\", \"count\": 4}"),
               ContainsSubstring("groups: expected at most 12 animals, got 13"));
    CHECK_THAT(whale_profiles::load_embedded_scene("nowhere").error, ContainsSubstring("no embedded scene 'nowhere'"));
}

TEST_CASE("the shipped scenes load and match their file names", "[scene]") {
    std::set<std::string_view> ids;
    for (const std::string_view id : whale_profiles::embedded_scene_ids()) {
        const auto result = whale_profiles::load_embedded_scene(id);
        INFO(result.error);
        REQUIRE(result.scene.has_value());
        CHECK((result.scene->id == id));
        ids.insert(id);
    }
    for (const char* id : {"calm", "active", "single", "upper_air", "arctic", "antarctic", "norway", "azores", "hawaii", "monterey", "maine", "deep", "dream", "nightmare"}) CHECK(ids.contains(id));
    const auto upper = whale_profiles::load_embedded_scene("upper_air").scene;
    REQUIRE(upper.has_value());
    CHECK_FALSE(upper->microphones.microphones[0].is_on);   // air microphone only
    for (const auto& group : upper->groups) {
        CHECK(whale_profiles::load_embedded_profile(group.profile).profile->environment.medium == whale_engine::Medium::air);
    }
}

TEST_CASE("every shipped profile stands on a shelf; every shelf has profiles", "[scene]") {
    std::set<whale_engine::Category> categories;
    for (const std::string_view id : whale_profiles::embedded_profile_ids()) {
        const auto result = whale_profiles::load_embedded_profile(id);
        INFO(result.error);
        REQUIRE(result.profile.has_value());
        categories.insert(result.profile->category);
    }
    CHECK(categories.size() == 3);
    std::string text(*whale_profiles::embedded_profile_text("humpback"));
    text.replace(text.find("\"baleen\""), 8, "\"fish\"");
    CHECK_THAT(whale_profiles::load_profile(text).error, ContainsSubstring("category: expected baleen, toothed or invented"));
}

TEST_CASE("every species in the water has a display depth of its own", "[scene]") {
    whale_profiles::LibraryResult library = whale_profiles::load_embedded_library();
    CHECK(library.error.empty());
    REQUIRE(library.profiles.size() == whale_profiles::embedded_profile_ids().size());
    for (const whale_engine::Profile& profile : library.profiles) {
        INFO(profile.id);
        const bool is_in_water = profile.environment.medium == whale_engine::Medium::water;
        CHECK((profile.display_depth_m > 0.0) == is_in_water);
    }
    library.profiles[0].display_depth_m = library.profiles[1].display_depth_m;
    CHECK_THAT(whale_profiles::display_depth_conflict(library.profiles), ContainsSubstring("displayDepthM: expected a depth of its own"));
}
