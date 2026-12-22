// Loads species profiles (schema v1, docs/profile-schema.md) from JSON into
// whale_engine::Profile and checks every field against its allowed range.
// Errors name the source, the field path and the expected range, e.g.
// "humpback.json: units[2] (grunt).contour.baseHz: expected 5 to 20000, got 2".
// The shipped profiles in profiles/data/*.json are embedded at build time.
#pragma once

#include <whale_engine/profile.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace whale_profiles {

// Result of loading: either a checked profile or one error message.
struct ProfileResult {
    std::optional<whale_engine::Profile> profile;
    std::string error;
};

// Parses and checks a profile; `source` prefixes error messages (a file name, say).
ProfileResult load_profile(std::string_view json_text, std::string_view source = "profile");

// Ids of the embedded profiles (file names of profiles/data/*.json without extension).
std::span<const std::string_view> embedded_profile_ids();

// JSON text of an embedded profile; empty when there is no such id.
std::optional<std::string_view> embedded_profile_text(std::string_view id);

// Loads an embedded profile by id; the error says so when the id is unknown.
ProfileResult load_embedded_profile(std::string_view id);

// All embedded profiles, or the first error.
struct LibraryResult {
    std::vector<whale_engine::Profile> profiles;
    std::string error;
};

// Loads every embedded profile and refuses two species at the same display depth.
LibraryResult load_embedded_library();

// Error text naming the first two species in the water with the same display depth; empty = none.
std::string display_depth_conflict(std::span<const whale_engine::Profile> profiles);

}  // namespace whale_profiles
