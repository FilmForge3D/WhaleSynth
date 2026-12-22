// A species profile as plain data (profile schema v1, docs/profile-schema.md): species
// defaults, units with their variation ranges, phrases, themes, song order and the
// environment start values. Built outside the audio thread by whale_profiles (it owns
// strings and vectors); the engine only reads it and swaps whole instances.
// References between groups are resolved to indices by the loader.
#pragma once

#include <whale_engine/granular_delay.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/noise.hpp>
#include <whale_engine/unit.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace whale_engine {

// Upper bound for units per profile (fixed-size per-unit state in the grammar); the loader
// rejects larger profiles. Synthesis §4 plans 10–30 units per species.
inline constexpr std::size_t MAX_PROFILE_UNITS = 64;

// Closed interval of a random draw.
struct Range {
    double low = 0.0;
    double high = 0.0;
};

// Group 2: limits and defaults that hold for the whole species.
struct SpeciesSettings {
    Range pitch_range_hz{20.0, 20000.0};
    double audible_octaves = 0.0;   // transposition that makes the species audible (plugin may override)
    bool is_formant_following = true;   // N15: false = transposing leaves the resonances where they are
};

// Group 6: how much each repetition of a unit may deviate.
struct UnitVariation {
    double duration_percent = 10.0;
    double pitch_semitones = 1.5;
    double formant_percent = 8.0;
    double mutation_weight = 1.0;   // 0 = does not take part in slow mutation
    // Texture variation: each draw is uniform in ±value, 0 = none.
    double harmonic_tilt_db = 0.0;    // harmonic k gets d·log2(k) dB (explicit levels) or tilt += d dB/oct
    double noise_percent = 0.0;       // noise level × (1 + d/100)
    double vibrato_percent = 0.0;     // vibrato depth × (1 + d/100)
    double glide_percent = 0.0;       // semitones of all contour points × (1 + d/100)
    double turning_point = 0.0;       // inner contour points shifted by d in normalised time
    double pulse_rate_percent = 0.0;  // pulse rate (start and end) × (1 + d/100)
    double pulse_depth = 0.0;         // pulse depth + d, clamped to 0..1
    double attack_percent = 0.0;      // envelope attack × (1 + d/100)
    double release_percent = 0.0;     // envelope release × (1 + d/100)
    double pitch_jitter_percent = 0.0;  // contour jitter fraction × (1 + d/100); up to 600, above 100 d in [-90, +value]
    // Asymmetric ranges: with a value >= 0 the draw is uniform in [-pitch_semitones, +up]
    // (resp. [-harmonic_tilt_db, +up]) instead of ±value; < 0 keeps the symmetric draw bit for bit.
    double pitch_semitones_up = -1.0;
    double harmonic_tilt_up_db = -1.0;
};

// Group 5b: how the weights of the source mixture vary from call to
// call. `Unit::excitation` holds amount, mixing and the weights of one call; this holds where those
// weights come from. A call blends the fit weights towards the equal weights by a blend drawn
// uniformly from `blend`, then jitters the result with a Dirichlet draw of spread `weight_spread`.
struct ExcitationVariation {
    std::array<double, 3> weights_fit{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};     // blend 0, normalised by the loader
    std::array<double, 3> weights_equal{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};   // blend 1
    Range blend{0.0, 1.0};
    double weight_spread = 0.0;   // standard deviation of one weight at mean 1/3; 0 = no jitter
};

// Group 3: one unit with its id; `unit.name` stays empty, use `Profile::unit` for a named copy.
struct ProfileUnit {
    std::string id;
    Unit unit{};
    UnitVariation variation{};
    ExcitationVariation excitation_variation{};
};

// Group 7 (G2): a lognormal pause, "median_s" <= 0 = not given (the old uniform range applies).
struct LogNormal {
    double median_s = 0.0;
    double sigma = 0.0;
    [[nodiscard]] bool is_given() const { return median_s > 0.0; }
};

// Most alternatives at one phrase position (G3); the grammar draws from a fixed array, no allocation.
inline constexpr std::size_t MAX_UNIT_CHOICES = 16;

// Group 7 (G3): one alternative at a phrase position, drawn with probability weight / sum of weights.
struct UnitChoice {
    std::size_t unit = 0;   // index into Profile::units
    double weight = 1.0;
};

// Longest chain phrase (G9); the end probability reaches 1 long before with any sensible rise.
inline constexpr std::size_t MAX_CHAIN_UNITS = 32;

// G9: end of a chain phrase. After the k-th call it ends with probability min(1, first + rise (k - 1)).
struct ChainEnd {
    double first = 0.05;
    double rise = 0.1;
};

// G9: a phrase built call by call. The first call is drawn from `start`, each next one from
// `next[previous unit]` (an empty list = the start weights), until the end draw stops it.
struct UnitChain {
    std::vector<UnitChoice> start{};
    std::vector<std::vector<UnitChoice>> next{};   // indexed by unit; empty or shorter = start weights
    ChainEnd end{};
    [[nodiscard]] bool is_given() const { return !start.empty(); }
};

// N9b: calls inside a phrase that the voice joins to the previous one without letting go.
struct LegatoSettings {
    double share = 0.0;      // chance per eligible call; 0 = every call starts fresh (as before N9b)
    double dip_db = -12.0;   // level at the join when the gap is too short for silence
};

// Group 7: a phrase is a fixed sequence of units with random gaps between them.
struct Phrase {
    std::string id;
    std::vector<std::size_t> units;   // indices into Profile::units; at a choice position the first alternative
    Range gap_s{0.4, 0.8};
    LogNormal gap_log{};              // G2: natural gap between calls (level 1), reached at pause stretch 1
    double repeat_gap_factor = 1.0;   // G2: gap between repetitions (level 2) = level-1 gap x this
    std::vector<std::vector<UnitChoice>> choices{};   // G3: per position, empty = fixed unit; empty list = no choices at all
    UnitChain chain{};   // G9: given = the phrase is built call by call; `units` then holds the start alternatives
    std::optional<LegatoSettings> legato{};   // N13c: joins of this phrase only; absent = the song's
};

// Group 7: a theme repeats one phrase a random number of times.
struct Theme {
    std::string id;
    std::size_t phrase = 0;   // index into Profile::phrases
    int repeat_low = 1;
    int repeat_high = 1;
};

// Group 7: themes mostly follow `order`; with 1 - stay_probability a random theme follows.
struct SongSettings {
    std::vector<std::size_t> order;   // indices into Profile::themes
    double stay_probability = 0.85;
    Range pause_s{1.0, 4.0};
    LogNormal pause_log{};   // G2: pause between themes (level 3); given = replaces pause_s
    double transition_probability = 0.0;   // G4: chance of a transition phrase at a theme change
    LegatoSettings legato{};   // N9b
};

// Group 8: environment start values; the plugin's controls override them.
struct EnvironmentSettings {
    double reverb_s = 6.0;
    double noise_bed = 0.0;  // see OceanSettings::noise_bed
    NoiseColor noise_color = NoiseColor::brown;
    double distance = 0.4;
    Medium medium = Medium::water;   // N14: selects distance, echo and Doppler behaviour
    double air_echo = 0.0;     // N14b, air only: level of the two late echoes, 1 = full
    double air_reverb = 1.0;   // N14b, air only: factor on the reverb send
    double fill = 0.0;         // N15: helium share 0..1, moves the resonances (vocal_tract.hpp)
    double altitude_m = 0.0;   // N15: thins the air and lifts the effect of a part filling
    double wind_db = -120.0;   // N18, air only: wind level (stereo RMS, dBFS); -120 = no wind
    double wind_gust = 0.15;   // N18: 0 = steady, 1 = stormy (N18b: default 0.15)
    double sway_width = 0.0;      // N21: slow swaying around the voice's pan, 0..1; 0 = still
    double sway_period_s = 24.0;  // N21: one sway from left to right and back
    double pitch_wander_semitones = 0.0;  // N21f: slow pitch wander across calls, +- this much; 0 = off
    double pitch_wander_period_s = 60.0;  // N21f: one wander up and down
    double level_db = 0.0;   // N21h: level trim of the whole voice (dry and send), to sit beside the other profiles
    GranularSettings grains{};   // N19: slow granular delay on the voice; mix 0 = off
};

// Shelf of the autoplayer the species stands in: seals stand with the toothed whales,
// invented = fantasy and SFX.
enum class Category : std::uint8_t { baleen, toothed, invented };

// Complete species profile (groups 1–8).
struct Profile {
    int schema_version = 1;
    std::string id;
    std::string name;
    Category category = Category::baleen;
    std::vector<std::string> image_tags;   // AP12: keywords for picture themes, no effect on the sound
    double group_distance = 0.13;          // AP3: animals of the species closer than this (distance control) form one group
    double display_depth_m = 0.0;          // A19: orders the species in the picture, not a diving depth; 0 = not in the water
    SpeciesSettings species{};
    std::vector<ProfileUnit> units;
    std::vector<Phrase> phrases;
    std::vector<Theme> themes;
    SongSettings song{};
    EnvironmentSettings environment{};

    // Copy of unit `index` whose name views this profile's id string (valid while it lives).
    [[nodiscard]] Unit unit(std::size_t index) const;
    // Index of the unit with `unit_id`, or units.size() when there is none.
    [[nodiscard]] std::size_t find_unit(std::string_view unit_id) const;
};

}  // namespace whale_engine
