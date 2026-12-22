// Whale voice: grammar-driven unit sequence through the voice environment, in fixed
// 32-sample blocks; lock-free profile exchange.
#include <whale_engine/whale_voice.hpp>

#include <whale_engine/vocal_tract.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Seed streams per voice part.
constexpr std::uint64_t RENDERER_STREAM = 21;
constexpr std::uint64_t GRAMMAR_STREAM = 22;
constexpr std::uint64_t GRANULAR_STREAM = 19;   // N19
constexpr std::uint64_t WANDER_STREAM = 1001;   // N21f, far above the grammar streams (22 + one per profile change)
constexpr std::uint64_t BUBBLE_STREAM = 20;   // G7, below the grammar streams (22 + one per profile change)
constexpr std::array<Medium, 2> MEDIA = {Medium::water, Medium::air};

}  // namespace

ProfileExchange::~ProfileExchange() {
    delete waiting_.load();
    delete retired_.load();
    delete current_;
}

void ProfileExchange::publish(std::unique_ptr<Profile> profile) {
    delete waiting_.exchange(profile.release(), std::memory_order_acq_rel);
}

void ProfileExchange::collect() { delete retired_.exchange(nullptr, std::memory_order_acq_rel); }

const Profile* ProfileExchange::acquire() {
    if (waiting_.load(std::memory_order_acquire) == nullptr || retired_.load(std::memory_order_acquire) != nullptr) {
        return current_;
    }
    Profile* fresh = waiting_.exchange(nullptr, std::memory_order_acq_rel);
    if (fresh == nullptr) return current_;
    // Only the audio thread fills the retire slot, and it was empty above, so this store
    // cannot drop a profile.
    retired_.store(current_, std::memory_order_release);
    current_ = fresh;
    return current_;
}

void WhaleVoice::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    seed_ = seed;
    renderer_.prepare(sample_rate, Random::for_stream(seed, RENDERER_STREAM).next_bits());
    bubbles_.prepare(sample_rate, Random::for_stream(seed, BUBBLE_STREAM).next_bits());
    granular_.prepare(sample_rate, Random::for_stream(seed, GRANULAR_STREAM).next_bits());
    for (const Medium medium : MEDIA) {
        propagations_[static_cast<std::size_t>(medium)].prepare(sample_rate, medium, settings_.distance);
    }
    _set_doppler();
    medium_ = Medium::water;
    has_sounded_ = false;
    placer_.prepare(sample_rate);
    placer_.reset(settings_.pan);
    sway_phase_ = 0.0;
    wander_phase_ = Random::for_stream(seed, WANDER_STREAM).uniform();
    wander_octaves_ = 0.0;
    profile_ = nullptr;
    has_pending_ = false;
    is_join_queued_ = false;
    gap_samples_ = 0;
    read_ = CONTROL_BLOCK_SIZE;
}

void WhaleVoice::set(const VoiceSettings& settings) {
    settings_ = settings;
    grammar_.set_controls(settings.grammar);
    for (Propagation& propagation : propagations_) propagation.set_distance(settings.distance);
    _set_doppler();
    _set_altitude();
    placer_.set_pan(settings.pan);
}

void WhaleVoice::_move_formants() {
    const EnvironmentSettings& environment = profile_->environment;
    double factor = formant_factor(settings_.fill.value_or(environment.fill), settings_.altitude_m.value_or(environment.altitude_m));
    // The renderer transposes the resonances with the pitch; this takes it back beforehand.
    if (!profile_->species.is_formant_following) factor *= std::exp2(-transpose_octaves_);
    shift_formants(event_.unit, factor);
}

void WhaleVoice::_set_altitude() {
    const double altitude_m = settings_.altitude_m.value_or(profile_ != nullptr ? profile_->environment.altitude_m : 0.0);
    propagations_[static_cast<std::size_t>(Medium::air)].set_altitude(altitude_m);
}

void WhaleVoice::_set_doppler() {
    for (const Medium medium : MEDIA) {
        propagations_[static_cast<std::size_t>(medium)].set_doppler(settings_.is_doppler_on.value_or(medium == Medium::air));
    }
}

void WhaleVoice::_sway() {
    if (profile_ == nullptr || profile_->environment.sway_width <= 0.0) return placer_.set_pan(settings_.pan);
    sway_phase_ += control_block_seconds(sample_rate_) / profile_->environment.sway_period_s;
    sway_phase_ -= std::floor(sway_phase_);
    const double offset = profile_->environment.sway_width * std::sin(2.0 * std::numbers::pi * sway_phase_);
    placer_.set_pan(std::clamp(settings_.pan + offset, -1.0, 1.0));
}

void WhaleVoice::_wander() {
    if (profile_ == nullptr || profile_->environment.pitch_wander_semitones <= 0.0) {
        wander_octaves_ = 0.0;
        return;
    }
    wander_phase_ += control_block_seconds(sample_rate_) / profile_->environment.pitch_wander_period_s;
    wander_phase_ -= std::floor(wander_phase_);
    wander_octaves_ = profile_->environment.pitch_wander_semitones / 12.0 * std::sin(2.0 * std::numbers::pi * wander_phase_);
    // A queued join keeps its transposition until the renderer switches over.
    if (renderer_.is_active() && !renderer_.is_connect_pending()) renderer_.update(sounding_unit_, sounding_transpose_ + wander_octaves_);
}

void WhaleVoice::set_profile(const Profile* profile) { next_profile_ = profile; }

void WhaleVoice::set_floor(SingingFloor* floor, std::size_t slot) {
    floor_ = floor;
    floor_slot_ = slot;
}

void WhaleVoice::trigger_theme(std::size_t theme) {
    grammar_.jump_to_theme(theme);
    // A unit already drawn and waiting in its gap is replaced by the theme's first unit.
    if (has_pending_) {
        has_pending_ = false;
        _draw_next_unit();
        gap_samples_ = 0;
    }
}

void WhaleVoice::_count_start() {
    ++units_started_;
    started_unit_index_ = event_.unit_index;
    started_theme_ = event_.theme;
    started_phrase_ = event_.phrase;
    sounding_unit_ = event_.unit;
    sounding_transpose_ = transpose_octaves_;
}

void WhaleVoice::_draw_next_unit() {
    if (next_profile_ != profile_) {
        profile_ = next_profile_;
        level_gain_ = profile_ != nullptr ? static_cast<float>(std::pow(10.0, profile_->environment.level_db / 20.0)) : 1.0f;
        if (profile_ != nullptr) grammar_.start(*profile_, Random::for_stream(seed_, GRAMMAR_STREAM + profile_count_++).next_bits());
    }
    if (profile_ == nullptr) return;
    event_ = grammar_.next();
    // The voice keeps a copy of the unit; its name would view the profile, which may be
    // retired while the unit still sounds.
    event_.unit.name = {};
    transpose_octaves_ = settings_.transpose_octaves >= 0.0 ? settings_.transpose_octaves : profile_->species.audible_octaves;
    _move_formants();
    gap_samples_ = std::llround(event_.gap_before_s * sample_rate_);
    has_pending_ = true;
    is_join_sent_ = false;
}

void WhaleVoice::_begin_propagation() {
    const Medium medium = profile_->environment.medium;
    Propagation& propagation = propagations_[static_cast<std::size_t>(medium)];
    propagation.set_air_space(profile_->environment.air_echo, profile_->environment.air_reverb);
    _set_altitude();
    granular_.set(profile_->environment.grains);
    if (medium != medium_ || !has_sounded_) propagation.enter();
    // Echo delays jump when they change, so they follow the distance between units only.
    propagation.update_echoes();
    medium_ = medium;
    has_sounded_ = true;
}

void WhaleVoice::_propagate() {
    std::array<float, CONTROL_BLOCK_SIZE> arriving{};
    send_.fill(0.0F);
    for (const Medium medium : MEDIA) {
        Propagation& propagation = propagations_[static_cast<std::size_t>(medium)];
        const bool is_current = medium == medium_;
        if (!is_current && !propagation.is_ringing()) continue;
        for (std::size_t index = 0; index < mono_.size(); ++index) {
            const PropagatedSample sample = propagation.process(is_current ? mono_[index] : 0.0F);
            arriving[index] += sample.direct;
            send_[index] += sample.send;
        }
    }
    for (std::size_t index = 0; index < mono_.size(); ++index) placer_.process(arriving[index], left_[index], right_[index]);
}

void WhaleVoice::_render_block() {
    // A queued join starts when the renderer switches over, during the previous block.
    if (is_join_queued_ && !renderer_.is_connect_pending()) {
        is_join_queued_ = false;
        _count_start();
    }
    // N9b: with joins in the profile the next unit is drawn while this one sounds, so a join can be
    // queued before its end. Without them the draw stays after the end, as before (bit-identical).
    if (renderer_.is_active() && profile_ != nullptr && profile_->song.legato.share > 0.0 && !has_pending_ &&
        !renderer_.is_connect_pending() && next_profile_ == profile_) {
        _draw_next_unit();
    }
    if (has_pending_ && event_.join_scale > 0.0 && !is_join_sent_ && renderer_.is_active()) {
        renderer_.connect(event_.unit, transpose_octaves_ + wander_octaves_, event_.join_scale, event_.dip_db, event_.gap_before_s);
        is_join_sent_ = true;
        // Without a gap the renderer switches on its own; with one the pending unit waits as usual.
        if (renderer_.is_connect_pending()) {
            has_pending_ = false;
            is_join_queued_ = true;
        }
    }
    if (!renderer_.is_active() && !bubbles_.is_running()) {
        if (!has_pending_) _draw_next_unit();
        const bool is_phrase_start = has_pending_ && event_.position == 0;
        const bool is_due = has_pending_ && gap_samples_ <= 0;
        if (is_due && floor_ != nullptr && is_phrase_start && !floor_->may_begin(floor_slot_)) {
            // A5: another one sings; the phrase waits, the clock of the song stands still.
        } else if (is_due) {
            _begin_propagation();
            if (event_.unit.bubbles.is_active) {
                bubbles_.start(event_.unit.bubbles, event_.unit.contour.duration_s, settings_.grammar.is_bubbles_on);
            } else if (is_join_sent_) {
                renderer_.start_joined(event_.unit, transpose_octaves_ + wander_octaves_);
            } else {
                renderer_.start(event_.unit, transpose_octaves_ + wander_octaves_);
            }
            has_pending_ = false;
            _count_start();
        } else if (has_pending_) {
            gap_samples_ -= CONTROL_BLOCK_SIZE;
        }
    }
    _wander();
    renderer_.render(mono_.data(), CONTROL_BLOCK_SIZE);
    bubbles_.render(mono_.data(), CONTROL_BLOCK_SIZE);
    granular_.process(mono_.data(), CONTROL_BLOCK_SIZE);
    _sway();
    _propagate();
}

void WhaleVoice::render(float* left, float* right, float* send, int samples) {
    int done = 0;
    while (done < samples) {
        if (read_ == CONTROL_BLOCK_SIZE) {
            _render_block();
            read_ = 0;
        }
        const int chunk = std::min(samples - done, CONTROL_BLOCK_SIZE - read_);
        for (int index = 0; index < chunk; ++index) {
            const auto from = static_cast<std::size_t>(read_ + index);
            left[done + index] += left_[from] * level_gain_;
            right[done + index] += right_[from] * level_gain_;
            send[done + index] += send_[from] * level_gain_;
        }
        read_ += chunk;
        done += chunk;
    }
}

}  // namespace whale_engine
