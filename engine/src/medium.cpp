// Air properties: ISO 2533 standard atmosphere, ISO 9613-1 absorption.
#include <whale_engine/medium.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

constexpr double ZERO_CELSIUS_K = 273.15;
// ISO 9613-1 reference values.
constexpr double REFERENCE_PRESSURE_KPA = 101.325;
constexpr double REFERENCE_TEMPERATURE_K = 293.15;
constexpr double TRIPLE_POINT_K = 273.16;
// ISO 9613-1: 343.2 m/s at 20 °C, growing with the root of the temperature.
constexpr double REFERENCE_SOUND_SPEED = 343.2;
// ISO 2533: lapse rate, sea-level temperature, exponent g·M/(R·L).
constexpr double LAPSE_K_PER_M = 0.0065;
constexpr double SEA_LEVEL_K = 288.15;
constexpr double PRESSURE_EXPONENT = 5.25588;

// Characteristic impedance (density · sound speed) up to a constant factor.
double _relative_impedance(const AirConditions& air) {
    return air.pressure_kpa / std::sqrt(air.temperature_c + ZERO_CELSIUS_K);
}

}  // namespace

AirConditions air_at_altitude(double altitude_m) {
    if (altitude_m <= 0.0) return {};   // exactly the defaults, without rounding through kelvin
    const double temperature_k = SEA_LEVEL_K - LAPSE_K_PER_M * std::clamp(altitude_m, 0.0, MAX_ALTITUDE_M);
    AirConditions air;
    air.temperature_c = temperature_k - ZERO_CELSIUS_K;
    air.pressure_kpa = REFERENCE_PRESSURE_KPA * std::pow(temperature_k / SEA_LEVEL_K, PRESSURE_EXPONENT);
    return air;
}

double air_sound_speed(const AirConditions& air) {
    return REFERENCE_SOUND_SPEED * std::sqrt((air.temperature_c + ZERO_CELSIUS_K) / REFERENCE_TEMPERATURE_K);
}

double thin_air_level_db(const AirConditions& air) {
    // A source moving with the same velocity radiates a pressure proportional to the impedance.
    return 20.0 * std::log10(_relative_impedance(air) / _relative_impedance(AirConditions{}));
}

double air_absorption_db_per_m(double frequency_hz, const AirConditions& air) {
    // ISO 9613-1:1993, equations (3) to (5), (B.2) and (B.3); all constants from there.
    const double temperature_k = air.temperature_c + ZERO_CELSIUS_K;
    const double pressure = air.pressure_kpa / REFERENCE_PRESSURE_KPA;
    const double warmth = temperature_k / REFERENCE_TEMPERATURE_K;
    const double saturation = std::pow(10.0, -6.8346 * std::pow(TRIPLE_POINT_K / temperature_k, 1.261) + 4.6151);
    const double vapour_percent = air.humidity_percent * saturation / pressure;
    const double oxygen_hz = pressure * (24.0 + 4.04e4 * vapour_percent * (0.02 + vapour_percent) / (0.391 + vapour_percent));
    const double nitrogen_hz = pressure / std::sqrt(warmth) *
                               (9.0 + 280.0 * vapour_percent * std::exp(-4.170 * (std::pow(warmth, -1.0 / 3.0) - 1.0)));
    const double square = frequency_hz * frequency_hz;
    const double oxygen = 0.01275 * std::exp(-2239.1 / temperature_k) / (oxygen_hz + square / oxygen_hz);
    const double nitrogen = 0.1068 * std::exp(-3352.0 / temperature_k) / (nitrogen_hz + square / nitrogen_hz);
    return 8.686 * square * (1.84e-11 / pressure * std::sqrt(warmth) + std::pow(warmth, -2.5) * (oxygen + nitrogen));
}

}  // namespace whale_engine
