// Whale group: places and moves the animals, hands them voices, renders them into the buses.
#include <whale_engine/whale_group.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Neighbouring places in a group, and the gap between two groups of a species, in units of the
// profile's group_distance (about one body length): overlapping bodies in the group, clear water
// between groups (mockup v3/v4).
constexpr double PLACE_SPACING = 0.38;
constexpr double GROUP_GAP = 1.5;
constexpr int SEPARATION_PASSES = 6;
// Time constant of swimming to a new anchor; about 4 s until it has arrived.
constexpr double SWIM_S = 1.2;
// While dragged the animal follows the hand almost directly.
constexpr double HOLD_S = 0.08;
// Bobbing: share of group_distance each of two slow waves moves the animal sideways, and their
// periods. Small enough that the level moves by well under 1 dB (24 dB over the whole range).
constexpr double BOB_SHARE = 0.05;
constexpr double BOB_PERIOD_LOW_S = 14.0, BOB_PERIOD_HIGH_S = 31.0;
constexpr double LIFT_PERIOD_LOW_S = 8.0, LIFT_PERIOD_HIGH_S = 13.0;
// Stereo: homes spread over +-0.65 by the golden ratio, each animal wanders +-0.3 around its own.
constexpr double PAN_SPREAD = 0.65, PAN_WANDER = 0.3;
constexpr double PAN_PERIOD_LOW_S = 40.0, PAN_PERIOD_HIGH_S = 90.0;
constexpr double GOLDEN_RATIO = 0.6180339887498949;
constexpr double LEAVE_S = 1.5;
constexpr double MUTE_S = 1.5;
constexpr double GAIN_SMOOTHING_S = 0.05;
// Animals of a loaded scene join in over this time instead of all at once.
constexpr double LOAD_SPREAD_S = 8.0;
// In water the voice follows the bobbing in steps: a distance that never rests would recompute its
// filter every sample. 0.002 is 0.05 dB. Air needs the smooth path for its Doppler shift.
constexpr double WATER_DISTANCE_STEP = 0.002;
constexpr double REVERB_GLIDE_S = 1.5;
constexpr double REVERB_STEP_S = 0.01;
constexpr std::uint64_t LAYOUT_STREAM = 51;
constexpr std::uint64_t FLOOR_STREAM = 52;

double _follow_share(double seconds, double time_constant_s) { return 1.0 - std::exp(-seconds / time_constant_s); }

double _place_offset(std::size_t place, std::size_t size, double group_distance) {
    return (static_cast<double>(place) - (static_cast<double>(size) - 1.0) / 2.0) * PLACE_SPACING * group_distance;
}

// Moves `value` linearly to `target`, full range in `duration_s`.
double _slide(double value, double target, double seconds, double duration_s) {
    const double step = seconds / duration_s;
    return value + std::clamp(target - value, -step, step);
}

}  // namespace

double WhaleGroup::Bob::advance(double seconds) {
    phase += rate_hz * seconds;
    phase -= std::floor(phase);
    return std::sin(2.0 * std::numbers::pi * phase);
}

void WhaleGroup::prepare(double sample_rate, std::span<const Profile* const> library) {
    sample_rate_ = sample_rate;
    tick_s_ = control_block_seconds(sample_rate);
    library_ = library;
    // Sizes every buffer of every voice; a later prepare() for a new animal reuses them.
    voices_ = std::vector<WhaleVoice>(MAX_SCENE_ANIMALS);
    for (WhaleVoice& voice : voices_) voice.prepare(sample_rate, 0);
    is_voice_taken_.fill(false);
    states_.fill({});
    swimmers_.fill({});
    count_ = 0;
    reverb_s_.fill(0.0);
    whale_gain_now_ = whale_gain_;
    set_seed(1);
}

void WhaleGroup::set_seed(std::uint64_t seed) {
    random_ = Random::for_stream(seed, LAYOUT_STREAM);
    pan_sequence_ = random_.uniform();
    if (count_ == 0) floor_.prepare(sample_rate_, Random::for_stream(seed, FLOOR_STREAM).next_bits());
}

AnimalState* WhaleGroup::_find(std::uint32_t id) {
    const auto found = std::find_if(states_.begin(), states_.begin() + static_cast<std::ptrdiff_t>(count_),
                                    [&](const AnimalState& state) { return state.id == id && !state.is_leaving; });
    return found == states_.begin() + static_cast<std::ptrdiff_t>(count_) ? nullptr : &*found;
}

std::size_t WhaleGroup::animal_count() const {
    return static_cast<std::size_t>(std::ranges::count_if(animals(), [](const AnimalState& state) { return !state.is_leaving; }));
}

std::size_t WhaleGroup::_group_size(std::uint32_t group) const {
    return static_cast<std::size_t>(
        std::ranges::count_if(animals(), [&](const AnimalState& state) { return !state.is_leaving && state.group == group; }));
}

std::uint32_t WhaleGroup::_create(std::size_t profile, double distance) {
    // Full of animals, or of ones still fading out after several quick scene changes.
    if (profile >= library_.size() || animal_count() >= MAX_SCENE_ANIMALS || count_ >= states_.size()) return 0;
    AnimalState& state = states_[count_];
    Swimmer& swimmer = swimmers_[count_];
    ++count_;
    state = {};
    swimmer = {};
    state.id = next_id_++;
    state.profile = profile;
    state.layer = random_.uniform();
    state.distance = swimmer.anchor = swimmer.position = std::clamp(distance, 0.0, 1.0);
    const auto bob = [&](double low_s, double high_s) { return Bob{random_.uniform(), 1.0 / random_.uniform(low_s, high_s)}; };
    for (Bob& wave : swimmer.sideways) wave = bob(BOB_PERIOD_LOW_S, BOB_PERIOD_HIGH_S);
    swimmer.upwards = bob(LIFT_PERIOD_LOW_S, LIFT_PERIOD_HIGH_S);
    swimmer.panning = bob(PAN_PERIOD_LOW_S, PAN_PERIOD_HIGH_S);
    pan_sequence_ = std::fmod(pan_sequence_ + GOLDEN_RATIO, 1.0);
    swimmer.base_pan = PAN_SPREAD * (2.0 * pan_sequence_ - 1.0);
    state.pan = swimmer.base_pan;
    swimmer.seed = random_.next_bits();
    return state.id;
}

double WhaleGroup::_separated(const AnimalState& state, double distance) const {
    const double gap = GROUP_GAP * library_[state.profile]->group_distance;
    for (int pass = 0; pass < SEPARATION_PASSES; ++pass) {
        const auto close = std::ranges::find_if(animals(), [&](const AnimalState& other) {
            return !other.is_leaving && other.id != state.id && other.profile == state.profile &&
                   std::abs(swimmers_[static_cast<std::size_t>(&other - states_.data())].anchor - distance) < gap - 1e-9;
        });
        if (close == animals().end()) break;
        const double anchor = swimmers_[static_cast<std::size_t>(&*close - states_.data())].anchor;
        const double direction = distance < anchor ? -1.0 : 1.0;
        double moved = anchor + direction * gap;
        if (moved < 0.0 || moved > 1.0) moved = anchor - direction * gap;
        distance = std::clamp(moved, 0.0, 1.0);
    }
    return distance;
}

void WhaleGroup::_assign_group(AnimalState& state, double distance) {
    distance = std::clamp(distance, 0.0, 1.0);
    const std::uint32_t previous = state.group;
    state.group = 0;   // so that its old group does not count it
    const AnimalState* nearest = nullptr;
    double nearest_difference = library_[state.profile]->group_distance;
    for (const AnimalState& other : animals()) {
        if (other.is_leaving || other.id == state.id || other.profile != state.profile) continue;
        const double difference = std::abs(_swimmer(other).anchor - distance);
        if (difference >= nearest_difference || _group_size(other.group) >= MAX_GROUP_ANIMALS) continue;
        nearest = &other;
        nearest_difference = difference;
    }
    if (nearest != nullptr) {
        state.group = nearest->group;
        _swimmer(state).anchor = _swimmer(*nearest).anchor;
    } else {
        state.group = previous != 0 && _group_size(previous) == 0 ? previous : next_id_++;
        _swimmer(state).anchor = _separated(state, distance);
    }
    _renumber();
}

void WhaleGroup::_renumber() {
    for (std::size_t index = 0; index < count_; ++index) {
        if (states_[index].is_leaving) continue;
        states_[index].place = static_cast<std::size_t>(std::count_if(states_.begin(), states_.begin() + static_cast<std::ptrdiff_t>(index),
            [&](const AnimalState& other) { return !other.is_leaving && other.group == states_[index].group; }));
    }
}

void WhaleGroup::add_group(std::size_t profile, int count, double distance, std::uint32_t muted) {
    std::uint32_t group = 0;
    for (int index = 0; index < std::min(count, static_cast<int>(MAX_GROUP_ANIMALS)); ++index) {
        const bool is_first = animal_count() == 0;
        const std::uint32_t id = _create(profile, distance);
        if (id == 0) return;
        AnimalState& state = *_find(id);
        Swimmer& swimmer = _swimmer(state);
        if (group == 0) {
            group = next_id_++;
            distance = _separated(state, swimmer.anchor);
        }
        state.group = group;
        state.is_muted = (muted >> index & 1U) != 0;
        swimmer.anchor = distance;
        const double wait_s = is_first ? 0.0 : random_.uniform(0.0, LOAD_SPREAD_S);
        swimmer.wait_ticks = std::llround(wait_s / tick_s_);
    }
    _renumber();
    for (AnimalState& state : std::span(states_.data(), count_)) {
        if (state.group != group || group == 0) continue;
        Swimmer& swimmer = _swimmer(state);
        swimmer.position = swimmer.anchor + _place_offset(state.place, _group_size(group), library_[profile]->group_distance);
    }
}

std::uint32_t WhaleGroup::add(std::size_t profile, double distance) {
    const std::uint32_t id = _create(profile, distance);
    if (id == 0) return 0;
    AnimalState& state = *_find(id);
    _swimmer(state).is_eager = true;
    _assign_group(state, distance);
    return id;
}

void WhaleGroup::clear() {
    for (AnimalState& state : std::span(states_.data(), count_)) state.is_leaving = true;
}

void WhaleGroup::remove(std::uint32_t id) {
    AnimalState* state = _find(id);
    if (state == nullptr) return;
    state->is_leaving = true;
    _renumber();
}

void WhaleGroup::hold(std::uint32_t id, double distance) {
    if (AnimalState* state = _find(id)) _swimmer(*state).held_at = std::clamp(distance, 0.0, 1.0);
}

void WhaleGroup::place(std::uint32_t id, double distance) {
    AnimalState* state = _find(id);
    if (state == nullptr) return;
    _swimmer(*state).held_at = -1.0;
    _assign_group(*state, distance);
}

void WhaleGroup::set_muted(std::uint32_t id, bool is_muted) {
    if (AnimalState* state = _find(id)) state->is_muted = is_muted;
}

void WhaleGroup::set_controls(double whale_gain, const GrammarControls& grammar) {
    whale_gain_ = whale_gain;
    grammar_ = grammar;
}

void WhaleGroup::_erase_gone() {
    for (std::size_t index = 0; index < count_;) {
        const bool is_gone = states_[index].is_leaving && (states_[index].presence <= 0.0 || swimmers_[index].voice == NO_VOICE);
        if (!is_gone) {
            ++index;
            continue;
        }
        if (swimmers_[index].voice != NO_VOICE) {
            is_voice_taken_[swimmers_[index].voice] = false;
            floor_.clear_singer(swimmers_[index].voice);
        }
        for (std::size_t next = index + 1; next < count_; ++next) {
            states_[next - 1] = states_[next];
            swimmers_[next - 1] = swimmers_[next];
        }
        --count_;
    }
}

void WhaleGroup::_swim(AnimalState& state, Swimmer& swimmer) {
    const double group_distance = library_[state.profile]->group_distance;
    const bool is_held = swimmer.held_at >= 0.0;
    double target = swimmer.held_at;
    if (!is_held) target = swimmer.anchor + _place_offset(state.place, std::max<std::size_t>(_group_size(state.group), 1), group_distance);
    swimmer.position += _follow_share(tick_s_, is_held ? HOLD_S : SWIM_S) * (target - swimmer.position);
    const double waves = swimmer.sideways[0].advance(tick_s_) + swimmer.sideways[1].advance(tick_s_);
    state.distance = std::clamp(swimmer.position + BOB_SHARE * group_distance * waves, 0.0, 1.0);
    state.lift = swimmer.upwards.advance(tick_s_);
    state.pan = std::clamp(swimmer.base_pan + PAN_WANDER * swimmer.panning.advance(tick_s_), -1.0, 1.0);
    if (state.is_leaving) state.presence = _slide(state.presence, 0.0, tick_s_, LEAVE_S);
    swimmer.audible = _slide(swimmer.audible, state.is_muted ? 0.0 : 1.0, tick_s_, MUTE_S);
}

void WhaleGroup::_give_voices() {
    for (std::size_t index = 0; index < count_; ++index) {
        Swimmer& swimmer = swimmers_[index];
        if (swimmer.voice != NO_VOICE || states_[index].is_leaving || swimmer.wait_ticks-- > 0) continue;
        const auto free = std::ranges::find(is_voice_taken_, false);
        if (free == is_voice_taken_.end()) return;   // one is still fading out
        *free = true;
        swimmer.voice = static_cast<std::size_t>(free - is_voice_taken_.begin());
        WhaleVoice& voice = voices_[swimmer.voice];
        swimmer.sent_distance = -1.0;
        _place_voice(states_[index], swimmer);   // before prepare(), which starts from these places without a glide
        voice.prepare(sample_rate_, swimmer.seed);
        voice.set_profile(library_[states_[index].profile]);
        voice.set_floor(&floor_, swimmer.voice);
        floor_.set_singer(swimmer.voice, states_[index].profile, states_[index].distance);
        if (swimmer.is_eager) floor_.give_free_pass(swimmer.voice);
        return;   // clearing the voice's buffers takes a moment: one per tick
    }
}

void WhaleGroup::_place_voice(const AnimalState& state, Swimmer& swimmer) {
    const bool is_air = library_[state.profile]->environment.medium == Medium::air;
    if (is_air || std::abs(state.distance - swimmer.sent_distance) > WATER_DISTANCE_STEP) swimmer.sent_distance = state.distance;
    VoiceSettings settings;
    settings.grammar = grammar_;
    settings.distance = swimmer.sent_distance;
    settings.pan = state.pan;
    voices_[swimmer.voice].set(settings);
}

void WhaleGroup::_render_voice(AnimalState& state, Swimmer& swimmer, MicrophoneMix& mix) {
    const Medium medium = library_[state.profile]->environment.medium;
    WhaleVoice& voice = voices_[swimmer.voice];
    _place_voice(state, swimmer);
    const bool is_heard = is_heard_[static_cast<std::size_t>(medium)] && !state.is_muted && !state.is_leaving;
    if (is_heard) floor_.set_singer(swimmer.voice, state.profile, state.distance);
    else floor_.clear_singer(swimmer.voice);
    left_.fill(0.0F);
    right_.fill(0.0F);
    send_.fill(0.0F);
    voice.render(left_.data(), right_.data(), send_.data(), CONTROL_BLOCK_SIZE);
    floor_.report(swimmer.voice, voice.is_in_phrase());
    state.is_sounding = voice.is_sounding();
    const VoiceBus bus = mix.bus(medium);
    const double target = whale_gain_now_ * swimmer.audible * state.presence;
    const double step = (target - swimmer.gain) / CONTROL_BLOCK_SIZE;
    for (std::size_t index = 0; index < left_.size(); ++index) {
        const auto gain = static_cast<float>(swimmer.gain + step * static_cast<double>(index + 1));
        bus.left[index] += gain * left_[index];
        bus.right[index] += gain * right_[index];
        bus.send[index] += gain * send_[index];
    }
    swimmer.gain = target;
}

// One reverb per microphone: the mean decay of its animals' profiles, glided so that it never jumps.
void WhaleGroup::_glide_reverb(MicrophoneMix& mix) {
    for (const Medium medium : {Medium::water, Medium::air}) {
        double sum = 0.0;
        int number = 0;
        for (const AnimalState& state : animals()) {
            const EnvironmentSettings& environment = library_[state.profile]->environment;
            if (state.is_leaving || environment.medium != medium) continue;
            sum += environment.reverb_s;
            ++number;
        }
        if (number == 0) continue;
        double& current = reverb_s_[static_cast<std::size_t>(medium)];
        const double target = sum / number;
        if (current == 0.0) current = target;
        else if (std::abs(target - current) > REVERB_STEP_S) current += _follow_share(tick_s_, REVERB_GLIDE_S) * (target - current);
        mix.set_reverb(medium, current);
    }
}

void WhaleGroup::move_tick() {
    _erase_gone();
    for (std::size_t index = 0; index < count_; ++index) _swim(states_[index], swimmers_[index]);
}

void WhaleGroup::render_tick(MicrophoneMix& mix) {
    move_tick();
    whale_gain_now_ += _follow_share(tick_s_, GAIN_SMOOTHING_S) * (whale_gain_ - whale_gain_now_);
    _give_voices();
    _glide_reverb(mix);
    floor_.advance_tick();
    for (std::size_t index = 0; index < count_; ++index) {
        if (swimmers_[index].voice != NO_VOICE) _render_voice(states_[index], swimmers_[index], mix);
    }
}

}  // namespace whale_engine
