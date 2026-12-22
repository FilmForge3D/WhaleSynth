// Scene loader: JSON fields with range checks into whale_engine::Scene.
#include <whale_profiles/scene_loader.hpp>

#include "embedded.hpp"
#include "json_reading.hpp"
#include "names.hpp"

#include <algorithm>
#include <format>
#include <utility>
#include <vector>

namespace whale_profiles {

namespace {

using namespace reading;
using whale_engine::Scene;

constexpr int SCENE_SCHEMA_VERSION = 1;
constexpr Range DIAL{0.0, 1.0};
// JSON numbers are doubles; above 2^53 neighbouring seeds would read as the same number.
constexpr double MAX_SEED = 9007199254740992.0;

bool _is_embedded_profile(std::string_view id) {
    return std::ranges::any_of(embedded::entries(), [&](const embedded::Entry& entry) { return entry.id == id; });
}

// Reads `key` as a whole number inside `allowed`; `value` stays when the field is absent.
double _whole_number(Checker& checker, const json& parent, const char* key, double value, Range allowed) {
    number(checker, parent, key, value);
    checker.range(key, value, allowed);
    if (value != std::floor(value)) checker.fail(key, "expected a whole number");
    return value;
}

void _read_header(Checker& checker, const json& root, Scene& scene) {
    const json* version = member(root, "schemaVersion");
    if (version == nullptr || !version->is_number_integer() || version->get<int>() != SCENE_SCHEMA_VERSION) {
        return checker.fail("schemaVersion", std::format("expected {}", SCENE_SCHEMA_VERSION));
    }
    scene.id = text(checker, root, "id");
    scene.name = text(checker, root, "name");
    scene.seed = static_cast<std::uint64_t>(_whole_number(checker, root, "seed", 1.0, {0.0, MAX_SEED}));
    number(checker, root, "levelDb", scene.level_db);
    checker.range("levelDb", scene.level_db, {-60.0, 12.0});
    if (member(root, "theme") != nullptr) scene.theme = text(checker, root, "theme");
}

// Optional list of muted places, counted from 0.
void _read_muted(Checker& checker, const json& entry, whale_engine::SceneGroup& group) {
    const json* places = member(entry, "muted");
    if (places == nullptr) return;
    if (!places->is_array()) return checker.fail("muted", "expected a list");
    for (const json& place : *places) {
        const int value = place.is_number_integer() ? place.get<int>() : -1;
        if (value < 0 || value >= group.count) return checker.fail("muted", std::format("expected places 0 to {}", group.count - 1));
        group.muted |= 1U << value;
    }
}

void _read_group(Checker& checker, const json& entry, Scene& scene) {
    if (!entry.is_object()) return checker.fail("", "expected an object");
    whale_engine::SceneGroup group;
    group.profile = text(checker, entry, "profile");
    if (!_is_embedded_profile(group.profile)) checker.fail("profile", std::format("unknown profile \"{}\"", group.profile));
    group.count = static_cast<int>(_whole_number(checker, entry, "count", 1.0, {1.0, static_cast<double>(whale_engine::MAX_GROUP_ANIMALS)}));
    number(checker, entry, "distance", group.distance);
    checker.range("distance", group.distance, DIAL);
    _read_muted(checker, entry, group);
    scene.groups.push_back(std::move(group));
}

// The list may be empty: an empty scene is a valid starting point.
void _read_groups(Checker& checker, const json& root, Scene& scene) {
    const json* groups = member(root, "groups");
    if (groups == nullptr || !groups->is_array()) return checker.fail("groups", "expected a list");
    std::size_t animals = 0;
    for (std::size_t index = 0; index < groups->size() && checker.is_ok(); ++index) {
        checker.set_path(std::format("groups[{}].", index));
        _read_group(checker, (*groups)[index], scene);
        if (checker.is_ok()) animals += static_cast<std::size_t>(scene.groups.back().count);
    }
    checker.set_path("");
    if (animals > whale_engine::MAX_SCENE_ANIMALS) {
        checker.fail("groups", std::format("expected at most {} animals, got {}", whale_engine::MAX_SCENE_ANIMALS, animals));
    }
}

void _read_controls(Checker& checker, const json& root, whale_engine::SceneControls& controls) {
    const json* group = object(checker, root, "controls");
    if (group == nullptr) return;
    checker.set_path("controls.");
    const std::pair<const char*, double*> dials[] = {{"whales", &controls.whales}, {"ocean", &controls.ocean},
        {"bubbles", &controls.bubbles}, {"wind", &controls.wind}, {"activity", &controls.activity}, {"weather", &controls.weather}};
    for (const auto& [key, value] : dials) {
        number(checker, *group, key, *value);
        checker.range(key, *value, DIAL);
    }
    checker.set_path("");
}

void _read_microphones(Checker& checker, const json& root, whale_engine::MicrophoneMixSettings& settings) {
    const json* group = object(checker, root, "microphones");
    if (group == nullptr) return;
    checker.set_path("microphones.");
    number(checker, *group, "fadeS", settings.fade_s);
    checker.range("fadeS", settings.fade_s, {0.02, 10.0});
    for (std::size_t medium = 0; medium < names::MEDIA.size() && checker.is_ok(); ++medium) {
        const std::string key(names::MEDIA[medium]);
        checker.set_path("microphones.");
        const json* microphone = object(checker, *group, key.c_str());
        if (microphone == nullptr) return;
        checker.set_path(std::format("microphones.{}.", key));
        boolean(checker, *microphone, "on", settings.microphones[medium].is_on);
        number(checker, *microphone, "ambienceDb", settings.microphones[medium].ambience_db);
        checker.range("ambienceDb", settings.microphones[medium].ambience_db, {whale_engine::AMBIENCE_TRIM_OFF_DB, 12.0});
    }
    checker.set_path("");
}

}  // namespace

SceneResult load_scene(std::string_view json_text, std::string_view source) {
    Checker checker(source);
    const json root = json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        checker.fail("", "not a JSON object");
        return {std::nullopt, checker.error()};
    }
    Scene scene;
    _read_header(checker, root, scene);
    if (checker.is_ok()) _read_groups(checker, root, scene);
    if (checker.is_ok()) _read_controls(checker, root, scene.controls);
    if (checker.is_ok()) _read_microphones(checker, root, scene.microphones);
    if (!checker.is_ok()) return {std::nullopt, checker.error()};
    return {std::move(scene), {}};
}

std::string write_scene(const Scene& scene) {
    using ordered = nlohmann::ordered_json;   // in the order a reader expects
    ordered groups = ordered::array();
    for (const whale_engine::SceneGroup& group : scene.groups) {
        ordered entry = {{"profile", group.profile}, {"count", group.count}, {"distance", group.distance}};
        for (int place = 0; place < group.count; ++place) {
            if ((group.muted >> place & 1U) != 0) entry["muted"].push_back(place);
        }
        groups.push_back(std::move(entry));
    }
    const whale_engine::SceneControls& controls = scene.controls;
    ordered microphones = {{"fadeS", scene.microphones.fade_s}};
    for (std::size_t medium = 0; medium < names::MEDIA.size(); ++medium) {
        const whale_engine::MicrophoneSettings& microphone = scene.microphones.microphones[medium];
        microphones[std::string(names::MEDIA[medium])] = {{"on", microphone.is_on}, {"ambienceDb", microphone.ambience_db}};
    }
    ordered root = {{"schemaVersion", SCENE_SCHEMA_VERSION}, {"id", scene.id}, {"name", scene.name}, {"seed", scene.seed}, {"levelDb", scene.level_db}};
    root["groups"] = std::move(groups);
    root["controls"] = {{"whales", controls.whales}, {"ocean", controls.ocean}, {"bubbles", controls.bubbles},
                        {"wind", controls.wind}, {"activity", controls.activity}, {"weather", controls.weather}};
    root["microphones"] = std::move(microphones);
    if (!scene.theme.empty()) root["theme"] = scene.theme;
    return root.dump(2) + "\n";
}

std::span<const std::string_view> embedded_scene_ids() {
    static const std::vector<std::string_view> ids = [] {
        std::vector<std::string_view> list;
        for (const auto& entry : embedded::scene_entries()) list.push_back(entry.id);
        return list;
    }();
    return ids;
}

SceneResult load_embedded_scene(std::string_view id) {
    for (const auto& entry : embedded::scene_entries()) {
        if (entry.id == id) return load_scene(entry.text, std::format("{}.json", id));
    }
    return {std::nullopt, std::format("no embedded scene '{}'", id)};
}

}  // namespace whale_profiles
