// Private: JSON names of the engine's enums, shared by the unit and profile readers.
#pragma once

#include <array>
#include <string_view>

namespace whale_profiles::names {

// Index = CurveShape value.
inline constexpr std::array<std::string_view, 4> SHAPES = {"linear", "exponential", "bezier", "overshoot"};
// Index = NoiseColor value.
inline constexpr std::array<std::string_view, 3> COLORS = {"white", "pink", "brown"};
// Index = MixingMode value.
inline constexpr std::array<std::string_view, 2> MIXING = {"sum", "commonPhase"};
// Index = Medium value.
inline constexpr std::array<std::string_view, 2> MEDIA = {"water", "air"};
// Index = Category value.
inline constexpr std::array<std::string_view, 3> CATEGORIES = {"baleen", "toothed", "invented"};

}  // namespace whale_profiles::names
