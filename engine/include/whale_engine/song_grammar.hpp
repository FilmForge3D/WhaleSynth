// Song grammar (synthesis §4, plan E15): song → theme → phrase → unit. Themes mostly follow
// the profile's order (Markov chain with stay probability), each theme repeats its phrase a
// random number of times, every repetition varies duration, pitch, formants and the texture
// (harmonic tilt, noise, vibrato, glide, turning point, pulsing, attack, release) within the
// unit's variation ranges and draws the weights of the source mixture (blend of fit and equal
// weights, Dirichlet jitter), and a slow mutation drifts each unit over minutes. Activity sets
// gaps and pauses, arousal sets pulsing, pitch and tempo. Blue whale runs on the same code.
//
// Pull model: the caller asks for the next unit when the previous one has ended, so the
// output does not depend on the audio block size. No allocation after start(); the profile
// must outlive the grammar (event units view its id strings).
#pragma once

#include <whale_engine/profile.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/unit.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// Performance controls (synthesis §6): activity, arousal, mutation 0..1; the G2 pause controls have a
// dial range but take any value >= 0 (typed values beyond the dial are allowed).
struct GrammarControls {
    double activity = 0.5;   // 0 = long gaps and pauses, 1 = dense
    double arousal = 0.5;    // pulsing faster, pitch higher, tempo quicker towards 1
    double mutation = 0.0;   // speed of the slow drift; 0 = units never drift
    double pause_stretch = 0.0;      // level 1, gap between calls: 0 = gapsS (dense), 1 = gapLog (nature), >1 beyond
    double phrase_gap_scale = 1.0;   // level 2, gap between phrases: x the profile's repeatGapFactor
    bool is_theme_pause_on = true;   // level 3, pause between themes; off = the level-2 gap instead
    double theme_pause_scale = 1.0;  // level 3 length factor
    double theme_pause_chance = 1.0; // G5: share of theme changes with the long pause (0..1); the rest get the level-2 gap
    double chain_structure = 0.5;    // G9: chain weights ^ ((1 - s) / s); 0.5 = the table, 1 = equal, 0 = always the strongest
    bool is_bubbles_on = true;       // G7: off = bubble units are silence of the same length (read by WhaleVoice)
};

// UnitEvent::repetition of a transition phrase (G4): first half of the previous theme's phrase, second half of this one.
inline constexpr int TRANSITION_REPETITION = -1;

// One unit to play, already varied, with where it sits in the song.
struct UnitEvent {
    Unit unit{};
    std::size_t unit_index = 0;
    std::size_t theme = 0;
    std::size_t phrase = 0;
    std::size_t position = 0;     // unit position within the phrase
    int repetition = 0;           // phrase repetition within the theme, from 0; TRANSITION_REPETITION = transition phrase (G4)
    double gap_before_s = 0.0;    // silence between the end of the previous unit and this one
    double join_scale = 0.0;      // N9b: > 0 = joined to the previous unit; scales the join time (spread)
    double dip_db = 0.0;          // N9b: level at the join when the gap is too short for silence
};

// Slow drift of one unit, applied on top of the per-repetition variation.
struct UnitMutation {
    double pitch_semitones = 0.0;
    double duration_factor = 1.0;
};

class SongGrammar {
public:
    // Starts at the first theme of the song order; `seed` fixes the whole sequence.
    void start(const Profile& profile, std::uint64_t seed);
    void set_controls(const GrammarControls& controls);
    // The next call of next() begins theme `theme` (index into Profile::themes) with no gap,
    // then the song continues from there. Out-of-range indices are ignored.
    void jump_to_theme(std::size_t theme);
    // Next unit; requires start() with a profile that has a song order.
    UnitEvent next();
    // Current drift of unit `index` (for tests and the lab's display).
    [[nodiscard]] UnitMutation mutation(std::size_t index) const;

private:
    void _begin_theme(std::size_t theme);
    void _choose_next_theme();
    void _mutate();
    double _call_gap();     // level 1 before activity
    double _phrase_gap();   // level 2 before activity
    double _theme_pause();  // level 3 before activity
    std::size_t _unit_at(const Phrase& phrase, std::size_t position);   // G3: fixed unit or weighted choice
    void _build_chain();   // G9: a new chain for the current phrase if it is a chain phrase (stream 10)
    std::size_t _draw_chain_step(const std::vector<UnitChoice>& alternatives);   // one weighted draw with chain_structure
    [[nodiscard]] std::size_t _length_of(const Phrase& phrase, bool is_previous) const;   // units or chain length
    std::size_t _unit_of(const Phrase& phrase, std::size_t position, bool is_previous);   // unit or chain unit
    [[nodiscard]] std::size_t _phrase_length() const;   // units in the current phrase (G4: also a transition phrase)
    std::size_t _current_unit();                        // unit at position_ (G4: also in a transition phrase)
    Unit _varied(std::size_t unit_index);
    void _decide_join(UnitEvent& event, bool is_inside_phrase);   // N9b: legato draw (stream 11)
    // Source weights of one call of a unit (blend of fit and equal weights, then jitter).
    std::array<double, 3> _draw_excitation_weights(const ExcitationVariation& variation);

    const Profile* profile_ = nullptr;
    GrammarControls controls_{};
    Random structure_{0};   // theme choice, repeats, gaps
    Random variation_{0};   // per-repetition deviations
    Random drift_{0};       // mutation, separate so mutation never changes the structure
    Random texture_{0};     // the nine texture draws per unit, separate so old profiles stay bit-identical
    Random excitation_{0};  // blend and weight jitter of the source mixture, separate for the same reason
    Random pitch_jitter_{0};  // pitch jitter variation, one number per call, separate for the same reason
    Random pause_{0};         // natural pauses (G2), separate for the same reason
    Random choice_{0};        // unit choices (G3), separate for the same reason
    Random transition_{0};    // transition decision (G4), separate for the same reason
    Random chain_{0};         // chain phrases (G9), separate for the same reason
    Random legato_{0};        // joins between calls, separate for the same reason
    bool is_previous_joinable_ = false;   // N9b: the previous unit can hand its voice on
    std::array<std::size_t, MAX_CHAIN_UNITS> chain_units_{};      // the current repetition's chain
    std::size_t chain_length_ = 0;
    std::array<std::size_t, MAX_CHAIN_UNITS> previous_chain_{};   // the previous theme's last chain (transition)
    std::size_t previous_chain_length_ = 0;
    std::size_t transition_phrase_ = 0;   // phrase of the previous theme while repetition_ is TRANSITION_REPETITION
    std::array<UnitMutation, MAX_PROFILE_UNITS> mutations_{};
    std::size_t order_position_ = 0;
    std::size_t theme_ = 0;
    int repeat_count_ = 0;
    int repetition_ = 0;
    std::size_t position_ = 0;
    bool is_first_ = true;
    std::size_t jump_theme_ = SIZE_MAX;   // SIZE_MAX = no jump requested
};

}  // namespace whale_engine
