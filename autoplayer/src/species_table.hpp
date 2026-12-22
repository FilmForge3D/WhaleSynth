// How the autoplayer shows a species: which picture, how big, on which lane. It belongs to the app
// and not to the profile, because the plugin shows the same profiles differently. Lanes in the
// water follow the profile's display depth; pictures, sizes and the lanes in the air are those of
// mockup v5.
#pragma once

#include <whale_engine/profile.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace walsynth_autoplayer {

enum class Habitat { water, surface, air };

struct SpeciesLook {
    std::string_view profile;      // profile id
    Habitat habitat = Habitat::water;
    std::string_view art;          // SVG name without extension
    double size = 1.0;             // body length against the humpback
    float body_y = 100.0f;         // middle of the body in the picture, which is 400 wide
    double air_lane = 0.0;         // only in the air: lanes from the top
    std::uint32_t mood = 0;        // ARGB the scene takes on around it; 0 = keeps the sea blue
};

// Look of `profile`; an unknown id gets the humpback's picture.
const SpeciesLook& look_of(std::string_view profile);

// German shelf name of a category.
const char* category_name(whale_engine::Category category);

// Name in the picture: without the additions that only tell profiles apart ("SFX", "(über Wasser)").
std::string display_name(const whale_engine::Profile& profile);

// The seal is one animal with two profiles: on the ice above the surface, else in the water.
inline constexpr std::string_view SEAL_IN_WATER = "seal_water";
inline constexpr std::string_view SEAL_ON_ICE = "seal_air";
bool is_seal(std::string_view profile);

}  // namespace walsynth_autoplayer
