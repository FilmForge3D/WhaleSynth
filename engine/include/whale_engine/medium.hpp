// The medium a voice sounds in and the state of the air. Plain values: sound speed,
// source level and absorption follow from temperature, humidity and pressure, and those from
// the altitude. Water keeps a fixed sound speed.
#pragma once

#include <cstdint>

namespace whale_engine {

// Order = names in the profile schema (profiles/src/names.hpp).
enum class Medium : std::uint8_t { water, air };

// Mean sound speed in sea water in m/s; real values run from about 1450 to 1550.
inline constexpr double WATER_SOUND_SPEED = 1500.0;
// Top of the troposphere, where the linear temperature fall of the standard atmosphere ends.
inline constexpr double MAX_ALTITUDE_M = 11000.0;

// State of the air; the defaults are the ISO 2533 standard atmosphere at sea level.
struct AirConditions {
    double temperature_c = 15.0;
    double humidity_percent = 70.0;
    double pressure_kpa = 101.325;
};

// Standard atmosphere at `altitude_m` (clamped to 0..MAX_ALTITUDE_M), humidity kept at 70 %.
[[nodiscard]] AirConditions air_at_altitude(double altitude_m);

// Sound speed in m/s.
[[nodiscard]] double air_sound_speed(const AirConditions& air);

// Level of the same source in this air relative to sea level, in dB (below 0 in thinner air).
[[nodiscard]] double thin_air_level_db(const AirConditions& air);

// Pure-tone atmospheric absorption after ISO 9613-1, in dB per metre.
[[nodiscard]] double air_absorption_db_per_m(double frequency_hz, const AirConditions& air);

}  // namespace whale_engine
