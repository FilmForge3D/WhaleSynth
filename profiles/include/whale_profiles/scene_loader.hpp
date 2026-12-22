// Loads and writes autoplayer scenes (scene schema v1, docs/autoplayer-struktur.md) from JSON into
// whale_engine::Scene and checks every field; errors name the source, the field path and the
// expected range, like the profile loader. The shipped scenes in profiles/scenes/*.json are embedded
// at build time and read-only.
#pragma once

#include <whale_engine/scene.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace whale_profiles {

// Result of loading: either a checked scene or one error message.
struct SceneResult {
    std::optional<whale_engine::Scene> scene;
    std::string error;
};

// Parses and checks a scene; its groups must name embedded profiles. `source` prefixes errors.
SceneResult load_scene(std::string_view json_text, std::string_view source = "scene");

// The scene as JSON text that load_scene() reads back to the same scene.
std::string write_scene(const whale_engine::Scene& scene);

// Ids of the embedded scenes (file names of profiles/scenes/*.json without extension).
std::span<const std::string_view> embedded_scene_ids();

// Loads an embedded scene by id; the error says so when the id is unknown.
SceneResult load_embedded_scene(std::string_view id);

}  // namespace whale_profiles
