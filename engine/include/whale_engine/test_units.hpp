// Hard-coded test units for listening gate H1: humpback whoop_up, moan_down,
// grunt, creak, squeak and blue-whale call_a (pulsed) and call_b (sweep). They stand in for
// profile data until schema v1 is decided; renderer and sound lab play them by name.
#pragma once

#include <whale_engine/unit.hpp>

#include <span>
#include <string_view>

namespace whale_engine {

// All test units, humpback first, then blue whale.
std::span<const Unit> test_units();

// Test unit named `name`, or nullptr if there is none.
const Unit* find_test_unit(std::string_view name);

}  // namespace whale_engine
