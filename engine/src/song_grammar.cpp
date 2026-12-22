// Song grammar: theme Markov chain, phrase repeats, per-repetition variation, slow drift.
#include <whale_engine/song_grammar.hpp>

#include <whale_engine/excitation_weights.hpp>

#include <algorithm>
#include <array>
#include <span>
#include <cmath>

namespace whale_engine {

namespace {

// Random streams of one grammar (Random::for_stream).
constexpr std::uint64_t STRUCTURE_STREAM = 1;
constexpr std::uint64_t VARIATION_STREAM = 2;
constexpr std::uint64_t DRIFT_STREAM = 3;
constexpr std::uint64_t TEXTURE_STREAM = 4;
// Stream 5 serves the excitation weights only; every unit draws the blend from it (one number,
// also at amount 0), the Dirichlet jitter draws only when weightSpread > 0. No other stream
// moves, so profiles without an excitation group render as before.
constexpr std::uint64_t EXCITATION_STREAM = 5;
// Stream 6 serves the pitch jitter variation only, one number per call also at range 0. The
// texture stream is shared by all units, so one more draw there would move every later call.
constexpr std::uint64_t PITCH_JITTER_STREAM = 6;
// Stream 7 serves the natural (lognormal) pauses of G2 only; at pause stretch 0 and without
// pauseLog nothing draws from it, so older profiles and settings render bit for bit as before.
constexpr std::uint64_t PAUSE_STREAM = 7;
// Stream 8 serves the unit choices of G3 only, one draw per call at a choice position.
constexpr std::uint64_t CHOICE_STREAM = 8;
// Stream 9 serves the transition decision of G4 only, one draw per theme change when transitionProbability > 0.
constexpr std::uint64_t TRANSITION_STREAM = 9;
// Stream 10 serves the chain phrases of G9 only: one weighted draw per call and one end draw after it.
constexpr std::uint64_t CHAIN_STREAM = 10;
// Stream 11 serves the joins of N9b only (share and time spread); without `legato` nothing draws from it.
// The spread of the join time, so no two joins take the same time (N9b listening: "a little delay").
constexpr double JOIN_SCALE_LOW = 0.7;
constexpr double JOIN_SCALE_HIGH = 1.4;
constexpr std::uint64_t LEGATO_STREAM = 11;
// Natural pauses are cut at median x e^(3 sigma): the lognormal tail would otherwise give rare
// pauses of an hour (sigma 1.1, median 25 s). The cut touches about 1 pause in 700.
constexpr double PAUSE_TAIL_SIGMAS = 3.0;
// Smallest old gap used in the log blend with the natural gap; ln(0) would be undefined.
constexpr double MIN_BLEND_GAP_S = 0.001;

// Smallest factor 1 + d/100 of a texture variation. Ranges are limited to 100 %, so only a
// draw of exactly -100 reaches it; it keeps durations and levels from becoming 0.
constexpr double MIN_VARIATION_FACTOR = 0.01;
// Largest pulse rate or pitch jitter range that is still drawn symmetrically (factor 0 at the low end).
constexpr double SYMMETRIC_LIMIT_PERCENT = 100.0;
// Lowest deviation of such a range above that limit: factor 0.1, so a grunt never drops below a
// tenth of its rate (the floor of the T2d listening files, listening_t2d.MIN_FACTOR).
constexpr double UPWARD_LOWEST_PERCENT = 90.0;
// Smallest gap between neighbouring contour points in normalised time.
constexpr double MIN_POINT_GAP = 0.01;

// Mutation per theme change at mutation 1 and weight 1: random-walk step and pull back
// towards 0. With themes of 20–60 s this drifts about a semitone over ten minutes and stays
// within the limits (synthesis §4: the song changes over minutes, not per phrase).
constexpr double DRIFT_PITCH_STEP_SEMITONES = 0.4;
constexpr double DRIFT_DURATION_STEP = 0.03;
constexpr double DRIFT_PULL = 0.97;
constexpr double DRIFT_PITCH_LIMIT_SEMITONES = 3.0;
constexpr double DRIFT_DURATION_LIMIT = 0.2;

// Arousal 0..1 maps to these spans around the neutral 0.5 (synthesis §6).
constexpr double AROUSAL_PITCH_SEMITONES = 2.0;   // ±1 semitone
constexpr double AROUSAL_PULSE_SPAN = 0.5;        // pulse rate × 0.75 … 1.25
constexpr double AROUSAL_TEMPO_SPAN = 0.3;        // durations × 1.15 … 0.85
// Activity 0..1 scales gaps and pauses from × 2 (sparse) down to × 0.5 (dense).
constexpr double ACTIVITY_GAP_SPAN = 1.5;

// One draw that is uniform in ±down, or in [-down, +up] when `up` >= 0. Always consumes one number
// and gives exactly u * down for the symmetric case, so profiles without `up` stay bit-identical.
double _draw_asymmetric(Random& random, double down, double up) {
    const double unit = random.uniform(-1.0, 1.0);
    if (up < 0.0) return unit * down;
    return -down + (unit + 1.0) * 0.5 * (down + up);
}

double _draw(Random& random, Range range) {
    return range.high > range.low ? random.uniform(range.low, range.high) : range.low;
}

// One lognormal pause, cut at PAUSE_TAIL_SIGMAS above the median.
double _draw_log_normal(Random& random, LogNormal pause) {
    const double exponent = std::min(random.normal(0.0, 1.0) * pause.sigma, PAUSE_TAIL_SIGMAS * pause.sigma);
    return pause.median_s * std::exp(exponent);
}
// Pulse rate or pitch jitter deviation in percent: uniform in ±range up to 100 (bit for
// bit as before); above 100 only the upper side grows, [-90, +range], because a factor below 0
// would pile every draw at the MIN_VARIATION_FACTOR floor. One number either way.
double _draw_upward_percent(Random& random, double range_percent) {
    if (range_percent <= SYMMETRIC_LIMIT_PERCENT) return random.uniform(-1.0, 1.0) * range_percent;
    return _draw_asymmetric(random, UPWARD_LOWEST_PERCENT, range_percent);
}

// One draw of every texture field, each uniform in ±field (0 field = 0 draw). Pitch jitter
// is the tenth field but is drawn by `_varied` from its own stream, not here.
struct TextureDraws {
    double harmonic_tilt_db;
    double noise_percent;
    double vibrato_percent;
    double glide_percent;
    double turning_point;
    double pulse_rate_percent;
    double pulse_depth;
    double attack_percent;
    double release_percent;
};

// Always draws all nine values in the fixed order of the schema table, so a field's value never
// moves the draws of the others.
TextureDraws _draw_texture(Random& random, const UnitVariation& range) {
    TextureDraws draws{};
    draws.harmonic_tilt_db = _draw_asymmetric(random, range.harmonic_tilt_db, range.harmonic_tilt_up_db);
    draws.noise_percent = random.uniform(-1.0, 1.0) * range.noise_percent;
    draws.vibrato_percent = random.uniform(-1.0, 1.0) * range.vibrato_percent;
    draws.glide_percent = random.uniform(-1.0, 1.0) * range.glide_percent;
    draws.turning_point = random.uniform(-1.0, 1.0) * range.turning_point;
    draws.pulse_rate_percent = _draw_upward_percent(random, range.pulse_rate_percent);
    draws.pulse_depth = random.uniform(-1.0, 1.0) * range.pulse_depth;
    draws.attack_percent = random.uniform(-1.0, 1.0) * range.attack_percent;
    draws.release_percent = random.uniform(-1.0, 1.0) * range.release_percent;
    return draws;
}

// 1 + d/100, floored so a scaled duration or level stays positive; exactly 1 for d = 0.
double _percent_factor(double deviation_percent) {
    return std::max(1.0 + deviation_percent / 100.0, MIN_VARIATION_FACTOR);
}

// Harmonic k gets d·log2(k) dB: added to the explicit levels, else to the tilt (d dB/octave).
void _tilt_spectrum(SpectrumSettings& spectrum, double deviation_db) {
    if (spectrum.harmonic_level_count <= 0) {
        spectrum.tilt_db_per_octave += deviation_db;
        return;
    }
    const auto count = static_cast<std::size_t>(std::min(spectrum.harmonic_level_count, static_cast<int>(MAX_PARTIALS)));
    for (std::size_t harmonic = 2; harmonic <= count; ++harmonic) {
        spectrum.harmonic_levels_db[harmonic - 1] += deviation_db * std::log2(static_cast<double>(harmonic));
    }
}

// Shifts the inner breakpoints together by `shift` in normalised time. The shift is clamped so
// the first and last inner point keep MIN_POINT_GAP to their neighbouring end points; the
// bounds always include 0 (also for a profile whose own gap is smaller), so 0 changes nothing.
void _shift_turning_points(ContourSettings& contour, double shift) {
    if (contour.point_count < 3) return;
    const std::size_t last = contour.point_count - 1;
    const double lowest = std::min(0.0, contour.points[0].time + MIN_POINT_GAP - contour.points[1].time);
    const double highest = std::max(0.0, contour.points[last].time - MIN_POINT_GAP - contour.points[last - 1].time);
    const double clamped = std::clamp(shift, lowest, highest);
    for (std::size_t index = 1; index < last; ++index) contour.points[index].time += clamped;
}

void _scale_glide(ContourSettings& contour, double factor) {
    for (std::size_t index = 0; index < contour.point_count; ++index) contour.points[index].semitones *= factor;
}

// Applies one call's texture draws to `unit`. All draws 0 leaves the
// unit unchanged bit for bit: only multiplications by 1.0 and additions of 0.0.
void _apply_texture(Unit& unit, const TextureDraws& draws) {
    _tilt_spectrum(unit.spectrum, draws.harmonic_tilt_db);
    unit.noise.level *= _percent_factor(draws.noise_percent);
    unit.contour.vibrato_depth_semitones *= _percent_factor(draws.vibrato_percent);
    _scale_glide(unit.contour, _percent_factor(draws.glide_percent));
    _shift_turning_points(unit.contour, draws.turning_point);
    const double pulse_rate = _percent_factor(draws.pulse_rate_percent);
    unit.pulse.rate_hz *= pulse_rate;
    if (unit.pulse_rate_end_hz > 0.0) unit.pulse_rate_end_hz *= pulse_rate;
    if (draws.pulse_depth != 0.0) unit.pulse.depth = std::clamp(unit.pulse.depth + draws.pulse_depth, 0.0, 1.0);
    unit.envelope.attack_s *= _percent_factor(draws.attack_percent);
    unit.envelope.release_s *= _percent_factor(draws.release_percent);}

}  // namespace

void SongGrammar::start(const Profile& profile, std::uint64_t seed) {
    profile_ = &profile;
    structure_ = Random::for_stream(seed, STRUCTURE_STREAM);
    variation_ = Random::for_stream(seed, VARIATION_STREAM);
    drift_ = Random::for_stream(seed, DRIFT_STREAM);
    texture_ = Random::for_stream(seed, TEXTURE_STREAM);
    excitation_ = Random::for_stream(seed, EXCITATION_STREAM);
    pitch_jitter_ = Random::for_stream(seed, PITCH_JITTER_STREAM);
    pause_ = Random::for_stream(seed, PAUSE_STREAM);
    choice_ = Random::for_stream(seed, CHOICE_STREAM);
    transition_ = Random::for_stream(seed, TRANSITION_STREAM);
    chain_ = Random::for_stream(seed, CHAIN_STREAM);
    legato_ = Random::for_stream(seed, LEGATO_STREAM);
    is_previous_joinable_ = false;
    chain_length_ = previous_chain_length_ = 0;
    mutations_.fill({});
    order_position_ = 0;
    position_ = 0;
    is_first_ = true;
    jump_theme_ = SIZE_MAX;
}

void SongGrammar::set_controls(const GrammarControls& controls) {
    controls_ = controls;
    controls_.activity = std::clamp(controls.activity, 0.0, 1.0);
    controls_.arousal = std::clamp(controls.arousal, 0.0, 1.0);
    controls_.mutation = std::clamp(controls.mutation, 0.0, 1.0);
    // The pause controls have no upper limit (user freedom beyond the dial range); times stay >= 0.
    controls_.pause_stretch = std::max(controls.pause_stretch, 0.0);
    controls_.phrase_gap_scale = std::max(controls.phrase_gap_scale, 0.0);
    controls_.theme_pause_scale = std::max(controls.theme_pause_scale, 0.0);
    controls_.theme_pause_chance = std::clamp(controls.theme_pause_chance, 0.0, 1.0);   // a probability
    controls_.chain_structure = std::clamp(controls.chain_structure, 0.0, 1.0);         // 0..1 spans the whole meaning
}

void SongGrammar::jump_to_theme(std::size_t theme) {
    if (profile_ != nullptr && theme < profile_->themes.size()) jump_theme_ = theme;
}

UnitMutation SongGrammar::mutation(std::size_t index) const { return mutations_.at(index); }

void SongGrammar::_begin_theme(std::size_t theme) {
    theme_ = theme;
    const Theme& entry = profile_->themes[theme];
    repeat_count_ = static_cast<int>(structure_.integer(entry.repeat_low, entry.repeat_high));
    repetition_ = 0;
    position_ = 0;
    _mutate();
    _build_chain();
}

void SongGrammar::_choose_next_theme() {
    const auto& order = profile_->song.order;
    const std::size_t previous_phrase = profile_->themes[theme_].phrase;
    previous_chain_ = chain_units_;
    previous_chain_length_ = chain_length_;
    if (structure_.uniform() < profile_->song.stay_probability) {
        order_position_ = (order_position_ + 1) % order.size();
    } else {
        order_position_ = static_cast<std::size_t>(structure_.integer(0, static_cast<std::int64_t>(order.size()) - 1));
    }
    _begin_theme(order[order_position_]);
    const double probability = profile_->song.transition_probability;
    if (probability > 0.0 && transition_.uniform() < probability) {
        repetition_ = TRANSITION_REPETITION;
        transition_phrase_ = previous_phrase;
    }
}

std::size_t SongGrammar::_length_of(const Phrase& phrase, bool is_previous) const {
    if (!phrase.chain.is_given()) return phrase.units.size();
    return is_previous ? previous_chain_length_ : chain_length_;
}

std::size_t SongGrammar::_unit_of(const Phrase& phrase, std::size_t position, bool is_previous) {
    if (!phrase.chain.is_given()) return _unit_at(phrase, position);
    return is_previous ? previous_chain_[position] : chain_units_[position];
}

std::size_t SongGrammar::_phrase_length() const {
    const std::size_t length = _length_of(profile_->phrases[profile_->themes[theme_].phrase], false);
    if (repetition_ != TRANSITION_REPETITION) return length;
    return _length_of(profile_->phrases[transition_phrase_], true) / 2 + (length - length / 2);
}

std::size_t SongGrammar::_current_unit() {
    const Phrase& phrase = profile_->phrases[profile_->themes[theme_].phrase];
    if (repetition_ != TRANSITION_REPETITION) return _unit_of(phrase, position_, false);
    const Phrase& from = profile_->phrases[transition_phrase_];
    const std::size_t from_count = _length_of(from, true) / 2;
    if (position_ < from_count) return _unit_of(from, position_, true);
    return _unit_of(phrase, _length_of(phrase, false) / 2 + position_ - from_count, false);
}

// Weights are divided by the strongest before the power, so a large exponent cannot overflow and
// the strongest keeps weight 1; structure 0 picks the first strongest without a draw.
std::size_t SongGrammar::_draw_chain_step(const std::vector<UnitChoice>& alternatives) {
    const std::size_t count = std::min(alternatives.size(), MAX_UNIT_CHOICES);
    double strongest = 0.0;
    std::size_t strongest_index = 0;
    for (std::size_t index = 0; index < count; ++index) {
        if (alternatives[index].weight > strongest) {
            strongest = alternatives[index].weight;
            strongest_index = index;
        }
    }
    const double structure = controls_.chain_structure;
    if (structure <= 0.0) return alternatives[strongest_index].unit;
    const double exponent = (1.0 - structure) / structure;
    std::array<double, MAX_UNIT_CHOICES> weights{};
    for (std::size_t index = 0; index < count; ++index) weights[index] = std::pow(alternatives[index].weight / strongest, exponent);
    return alternatives[chain_.weighted(std::span<const double>(weights.data(), count))].unit;
}

void SongGrammar::_build_chain() {
    const UnitChain& chain = profile_->phrases[profile_->themes[theme_].phrase].chain;
    if (!chain.is_given()) return;
    chain_units_[0] = _draw_chain_step(chain.start);
    chain_length_ = 1;
    while (chain_length_ < MAX_CHAIN_UNITS) {
        const double end = chain.end.first + chain.end.rise * static_cast<double>(chain_length_ - 1);
        if (chain_.uniform() < end) break;
        const std::size_t previous = chain_units_[chain_length_ - 1];
        const bool has_next = previous < chain.next.size() && !chain.next[previous].empty();
        chain_units_[chain_length_++] = _draw_chain_step(has_next ? chain.next[previous] : chain.start);
    }
}

void SongGrammar::_mutate() {
    const std::size_t count = std::min(profile_->units.size(), MAX_PROFILE_UNITS);
    for (std::size_t index = 0; index < count; ++index) {
        // Always draw, so the drift stream does not depend on the mutation amount.
        const double pitch_step = drift_.normal(0.0, DRIFT_PITCH_STEP_SEMITONES);
        const double duration_step = drift_.normal(0.0, DRIFT_DURATION_STEP);
        const double amount = controls_.mutation * profile_->units[index].variation.mutation_weight;
        UnitMutation& state = mutations_[index];
        state.pitch_semitones = std::clamp(DRIFT_PULL * state.pitch_semitones + amount * pitch_step,
                                           -DRIFT_PITCH_LIMIT_SEMITONES, DRIFT_PITCH_LIMIT_SEMITONES);
        const double duration = DRIFT_PULL * (state.duration_factor - 1.0) + amount * duration_step;
        state.duration_factor = 1.0 + std::clamp(duration, -DRIFT_DURATION_LIMIT, DRIFT_DURATION_LIMIT);
    }
}

Unit SongGrammar::_varied(std::size_t unit_index) {
    Unit unit = profile_->unit(unit_index);
    const UnitVariation& range = profile_->units[unit_index].variation;
    const UnitMutation& drift = mutations_[unit_index];
    const double duration_deviation = variation_.uniform(-1.0, 1.0) * range.duration_percent / 100.0;
    const double pitch_deviation = _draw_asymmetric(variation_, range.pitch_semitones, range.pitch_semitones_up);
    const double formant_deviation = variation_.uniform(-1.0, 1.0) * range.formant_percent / 100.0;
    const double arousal = controls_.arousal - 0.5;

    const double tempo = 1.0 - arousal * AROUSAL_TEMPO_SPAN;
    unit.contour.duration_s *= (1.0 + duration_deviation) * drift.duration_factor * tempo;
    const double semitones = pitch_deviation + drift.pitch_semitones + arousal * AROUSAL_PITCH_SEMITONES;
    const Range limits = profile_->species.pitch_range_hz;
    unit.contour.base_hz = std::clamp(unit.contour.base_hz * std::exp2(semitones / 12.0), limits.low, limits.high);
    unit.formants.shift *= 1.0 + formant_deviation;
    const double pulse = 1.0 + arousal * AROUSAL_PULSE_SPAN;
    unit.pulse.rate_hz *= pulse;
    if (unit.pulse_rate_end_hz > 0.0) unit.pulse_rate_end_hz *= pulse;
    _apply_texture(unit, _draw_texture(texture_, range));
    unit.contour.jitter_fraction *= _percent_factor(_draw_upward_percent(pitch_jitter_, range.pitch_jitter_percent));
    const auto weights = _draw_excitation_weights(profile_->units[unit_index].excitation_variation);
    if (unit.excitation.amount > 0.0) unit.excitation.weights = weights;
    return unit;
}

std::array<double, 3> SongGrammar::_draw_excitation_weights(const ExcitationVariation& variation) {
    const double blend = variation.blend.low + excitation_.uniform() * (variation.blend.high - variation.blend.low);
    return draw_weights(blended_weights(variation.weights_fit, variation.weights_equal, blend), variation.weight_spread,
                        excitation_);
}

double SongGrammar::_call_gap() {
    const Phrase& phrase = profile_->phrases[profile_->themes[theme_].phrase];
    const double old_gap_s = _draw(structure_, phrase.gap_s);
    const double stretch = controls_.pause_stretch;
    if (stretch == 0.0 || !phrase.gap_log.is_given()) return old_gap_s;
    // Geometric blend: the two lengths differ by more than ten times, a linear blend would let the
    // long one dominate the middle of the dial. Above 1 it extrapolates beyond nature.
    const double natural_s = _draw_log_normal(pause_, phrase.gap_log);
    const double log_gap = (1.0 - stretch) * std::log(std::max(old_gap_s, MIN_BLEND_GAP_S)) + stretch * std::log(natural_s);
    return std::exp(log_gap);
}

double SongGrammar::_phrase_gap() {
    const Phrase& phrase = profile_->phrases[profile_->themes[theme_].phrase];
    return _call_gap() * phrase.repeat_gap_factor * controls_.phrase_gap_scale;
}

double SongGrammar::_theme_pause() {
    if (!controls_.is_theme_pause_on) return _phrase_gap();
    // G5: drawn only below 1, so the default leaves the pause stream untouched.
    if (controls_.theme_pause_chance < 1.0 && pause_.uniform() >= controls_.theme_pause_chance) return _phrase_gap();
    const SongSettings& song = profile_->song;
    const double pause_s = song.pause_log.is_given() ? _draw_log_normal(pause_, song.pause_log) : _draw(structure_, song.pause_s);
    return pause_s * controls_.theme_pause_scale;
}

std::size_t SongGrammar::_unit_at(const Phrase& phrase, std::size_t position) {
    if (position >= phrase.choices.size() || phrase.choices[position].empty()) return phrase.units[position];
    const auto& choice = phrase.choices[position];
    std::array<double, MAX_UNIT_CHOICES> weights{};
    const std::size_t count = std::min(choice.size(), MAX_UNIT_CHOICES);
    for (std::size_t index = 0; index < count; ++index) weights[index] = choice[index].weight;
    return choice[choice_.weighted(std::span<const double>(weights.data(), count))].unit;
}

UnitEvent SongGrammar::next() {
    const double gap_scale = 2.0 - ACTIVITY_GAP_SPAN * controls_.activity;
    double gap_s = 0.0;
    bool is_inside_phrase = false;
    if (jump_theme_ != SIZE_MAX) {
        is_first_ = false;
        const auto& order = profile_->song.order;
        const auto found = std::find(order.begin(), order.end(), jump_theme_);
        if (found != order.end()) order_position_ = static_cast<std::size_t>(found - order.begin());
        _begin_theme(jump_theme_);
        jump_theme_ = SIZE_MAX;
    } else if (is_first_) {
        is_first_ = false;
        _begin_theme(profile_->song.order[0]);
    } else if (++position_ < _phrase_length()) {
        gap_s = _call_gap() * gap_scale;
        is_inside_phrase = true;
    } else if (++repetition_ < repeat_count_) {
        position_ = 0;
        _build_chain();
        gap_s = _phrase_gap() * gap_scale;
    } else {
        _choose_next_theme();
        gap_s = _theme_pause() * gap_scale;
    }
    const std::size_t phrase = profile_->themes[theme_].phrase;
    const std::size_t unit_index = _current_unit();
    UnitEvent event{_varied(unit_index), unit_index, theme_, phrase, position_, repetition_, gap_s};
    _decide_join(event, is_inside_phrase);
    return event;
}

namespace {

// N9b: a unit can join or be joined when it is a voice: no bubbles, no discrete clicks (they have
// their own source and window), burst pulses (rate from pitch) count as voice.
bool _is_joinable(const Unit& unit) {
    const auto is_discrete = [](const ClickSettings& clicks) { return clicks.is_active && !clicks.is_rate_from_pitch; };
    return !unit.bubbles.is_active && !is_discrete(unit.clicks) && !(unit.second.is_active && is_discrete(unit.second.clicks));
}

// The phrase's own joins, or the song's.
const LegatoSettings& _legato(const Profile& profile, std::size_t phrase) {
    const auto& own = profile.phrases[phrase].legato;
    return own.has_value() ? *own : profile.song.legato;
}

}  // namespace

void SongGrammar::_decide_join(UnitEvent& event, bool is_inside_phrase) {
    const LegatoSettings& legato = _legato(*profile_, event.phrase);
    const bool is_joinable = _is_joinable(event.unit);
    const bool is_candidate = legato.share > 0.0 && is_inside_phrase && is_previous_joinable_ && is_joinable;
    is_previous_joinable_ = is_joinable;
    if (!is_candidate || legato_.uniform() >= legato.share) return;
    event.join_scale = legato_.uniform(JOIN_SCALE_LOW, JOIN_SCALE_HIGH);
    event.dip_db = legato.dip_db;
}

}  // namespace whale_engine
