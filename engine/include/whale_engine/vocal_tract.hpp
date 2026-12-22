// Resonance of the body independent of the pitch: helium carries sound about three
// times as fast as air, so every resonance moves up while the tone keeps its pitch. Most units
// carry their resonances in the harmonic levels instead of the formant bank, so both move, and
// the breath noise's band with them. The source's own roll-off stays where it is.
#pragma once

#include <whale_engine/unit.hpp>

namespace whale_engine {

// Factor on every resonance for a helium share `fill` (0 = air → 1, 1 = helium → 3). Altitude
// raises the factor of a part filling, as air is let out on the climb; 0 and 1 stay put.
// N15b: fill 1..2 goes on to factor 5 (fantasy, no altitude effect).
[[nodiscard]] double formant_factor(double fill, double altitude_m);

// Moves the unit's resonances (N17b: also the creaking skin) by `factor`, pitch and timing unchanged; factor 1 = untouched.
void shift_formants(Unit& unit, double factor);

}  // namespace whale_engine
