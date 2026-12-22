// One unit ("Laut") as JSON, in the field names of profile schema v1 (docs/profile-schema.md,
// groups 4, 5 and 5b). Single source of the format for the sound lab's export, the renderer's
// --unit-json and the auto-fit; the profile loader reuses it per unit.
// Writing then reading a unit gives back the identical unit: doubles round-trip exactly.
#pragma once

#include <whale_engine/profile.hpp>
#include <whale_engine/unit.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace whale_profiles {

// A parsed unit. `unit.name` is left empty because `Unit` only holds a view: point it at
// `name` once the ParsedUnit sits where it will live. `unit.excitation.weights` is the mean call
// (the blend range's middle, no jitter); `excitation_variation` holds the raw fields as read,
// the profile loader checks and normalises them.
struct ParsedUnit {
    std::string name;
    whale_engine::Unit unit;
    double audible_octaves = 0.0;
    whale_engine::ExcitationVariation excitation_variation;
};

// Result of parsing: either a unit or an error naming the field ("spectrum.drift: ...").
struct UnitJsonResult {
    std::optional<ParsedUnit> parsed;
    std::string error;
};

// Writes `unit` as a JSON object (pretty-printed) with `audible_octaves` as "audibleOctaves".
// The "excitation" group is written when the unit's excitation differs from the default; its
// call weights go out as weightsFit with blend [0, 0], which reads back as the same unit.
std::string unit_to_json(const whale_engine::Unit& unit, double audible_octaves);

// Parses a unit object; fields left out keep the defaults of the engine structs.
UnitJsonResult unit_from_json(std::string_view json_text);

}  // namespace whale_profiles
