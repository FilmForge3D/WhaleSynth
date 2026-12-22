// Table of species looks.
#include "species_table.hpp"

#include <algorithm>
#include <array>

namespace walsynth_autoplayer {

namespace {

using enum Habitat;

constexpr SpeciesLook UNKNOWN{"", water, "humpback", 1.0};

constexpr std::array<SpeciesLook, 25> LOOKS = {{
    {"humpback", water, "humpback", 1.0},
    {"blue", water, "blue", 1.5},
    {"fin", water, "fin", 1.3},
    {"bowhead", water, "bowhead", 1.1},
    {"minke", water, "minke", 0.7},
    {"right", water, "right", 1.1},
    {"gray", water, "gray", 1.0},
    {"brydes", water, "brydes", 1.0},
    {"dolphin", water, "dolphin", 0.5},
    {"orca", water, "orca", 0.8},
    {"beluga", water, "beluga", 0.6},
    {"narwhal", water, "narwhal", 0.6},
    {"pilot", water, "pilot", 0.6},
    {"sperm", water, "sperm", 1.1},
    {"beaked", water, "beaked", 0.6},
    {SEAL_IN_WATER, water, "seal", 0.45},
    {SEAL_ON_ICE, surface, "seal-ice", 0.45},
    {"helium", air, "helium", 1.0, 89.0f, 1.6, 0xffe8b98a},
    {"star", air, "star", 1.0, 100.0f, 0.6, 0xff4a4f9e},
    {"crystal", water, "crystal", 0.9, 100.0f, 0.0, 0xffa7cbd5},
    {"metal", water, "metal", 1.2, 100.0f, 0.0, 0xff8a4030},
    {"sfx_vast", water, "sfx_vast", 1.6, 100.0f, 0.0, 0xff356a7c},
    {"sfx_drift", water, "sfx_drift", 0.8, 100.0f, 0.0, 0xffa58fc8},
    {"sfx_nightmare", water, "sfx_nightmare", 0.9, 95.0f, 0.0, 0xff7a5f78},
    {"sfx_abyss", water, "sfx_abyss", 0.9, 83.0f, 0.0, 0xff101c30},
}};

}  // namespace

const SpeciesLook& look_of(std::string_view profile) {
    const auto found = std::ranges::find(LOOKS, profile, &SpeciesLook::profile);
    return found == LOOKS.end() ? UNKNOWN : *found;
}

const char* category_name(whale_engine::Category category) {
    switch (category) {
        case whale_engine::Category::baleen: return "Bartenwale";
        case whale_engine::Category::toothed: return "Zahnwale & Robben";
        case whale_engine::Category::invented: break;
    }
    return "Fantasy & SFX";
}

std::string display_name(const whale_engine::Profile& profile) {
    std::string name = profile.name.substr(0, profile.name.find(" ("));
    if (name.starts_with("SFX ")) name.erase(0, 4);
    return name;
}

bool is_seal(std::string_view profile) { return profile == SEAL_IN_WATER || profile == SEAL_ON_ICE; }

}  // namespace walsynth_autoplayer
