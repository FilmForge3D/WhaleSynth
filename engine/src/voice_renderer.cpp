// VoiceRenderer implementation.
#include <whale_engine/voice_renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Stream ids for Random::for_stream: one per random consumer inside a voice.
constexpr std::uint64_t STREAM_CONTOUR = 1;
constexpr std::uint64_t STREAM_OSCILLATORS = 2;
constexpr std::uint64_t STREAM_NOISE = 3;
constexpr std::uint64_t STREAM_EXCITATION = 4;   // own stream: units without excitation keep their numbers
constexpr std::uint64_t STREAM_CLICKS = 5;       // N2, own stream for the same reason
constexpr std::uint64_t STREAM_SECOND_CONTOUR = 6;   // N5, own streams for the same reason
constexpr std::uint64_t STREAM_SECOND_BANK = 7;
constexpr std::uint64_t STREAM_SECOND_CLICKS = 8;   // N7b
constexpr std::uint64_t STREAM_COURSE = 9;           // N12d
constexpr std::uint64_t STREAM_SECOND_COURSE = 10;
constexpr std::uint64_t STREAM_SECOND_EXCITATION = 11;
constexpr std::uint64_t STREAM_NOISE_PULSE = 12;     // N12c
constexpr std::uint64_t STREAM_CREAK = 13;           // N17
static_assert(CONTROL_BLOCK_SIZE == EXCITATION_BLOCK_SAMPLES);
// Headroom: tone peaks at 1, noise and up to 4 resonant formant bands add on top; −6 dB keeps
// the test units under 0 dBFS (checked by the renderer statistics, plan E9).
constexpr float OUTPUT_GAIN = 0.5f;

// Derives a seed for one consumer and one start, so every unit start gets fresh numbers.
std::uint64_t _stream_seed(std::uint64_t seed, std::uint64_t start_count, std::uint64_t stream) {
    return Random::for_stream(seed ^ (start_count * 0x9E3779B97F4A7C15ULL), stream).next_bits();
}

}  // namespace

void VoiceRenderer::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    seed_ = seed;
    start_count_ = 0;
    pulse_.prepare(sample_rate);
    formants_.prepare(sample_rate);
    envelope_.prepare(sample_rate);
    oscillators_.prepare(sample_rate, seed);
    excitation_.prepare(sample_rate, seed);
    noise_.prepare(sample_rate, seed);
    noise_pulse_.prepare(sample_rate);
    clicks_.prepare(sample_rate, seed);
    second_excitation_.prepare(sample_rate, seed);
    second_pulse_.prepare(sample_rate);
    second_clicks_.prepare(sample_rate, seed);
    for (ModalBody& body : bodies_) body.prepare(sample_rate);
    creak_.prepare(sample_rate, seed);
    is_active_ = false;
}

Unit VoiceRenderer::_transposed(const Unit& unit, double transpose_octaves) {
    Unit transposed = unit;
    const double factor = std::exp2(transpose_octaves);
    transposed.contour.base_hz *= factor;
    transposed.second.contour.base_hz *= factor;
    transposed.second.contour.duration_s = transposed.contour.duration_s;
    transposed.formants.shift *= factor;
    transposed.noise.band_hz *= factor;
    return transposed;
}

void VoiceRenderer::update(const Unit& unit, double transpose_octaves) {
    unit_ = _transposed(unit, transpose_octaves);
    contour_.update(unit_.contour);
    second_contour_.update(unit_.second.contour);
}

void VoiceRenderer::start(const Unit& unit, double transpose_octaves) {
    unit_ = _transposed(unit, transpose_octaves);

    ++start_count_;
    contour_.start(unit_.contour, _stream_seed(seed_, start_count_, STREAM_CONTOUR));
    oscillators_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_OSCILLATORS));
    excitation_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_EXCITATION));
    noise_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_NOISE));
    course_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_COURSE));
    second_course_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_SECOND_COURSE));
    is_course_fresh_ = true;
    formants_.prepare(sample_rate_);
    pulse_.reset_rate(unit_.pulse.rate_hz);
    noise_pulse_.reset_rate(unit_.pulse.rate_hz);
    noise_pulse_.seed_spread(_stream_seed(seed_, start_count_, STREAM_NOISE_PULSE));
    clock_.reset();

    frequency_hz_ = contour_.curve_hz();
    oscillators_.reset_frequency(frequency_hz_);
    excitation_.reset_frequency(frequency_hz_);
    is_bank_current_ = true;
    is_excitation_current_ = true;
    _start_clicks_and_second();
    envelope_.start(unit_.envelope);
    is_active_ = true;
    is_released_ = false;
    is_connect_pending_ = false;
    is_glide_out_ = false;
    has_glide_in_ = false;
    transition_position_ = 1.0;
    dip_gain_ = 1.0f;
    dip_gain_step_ = 0.0f;
}

void VoiceRenderer::_start_body() {
    if (!unit_.body.is_active) return;
    body_index_ = 1 - body_index_;
    const ClickSettings& clicks = unit_.clicks;
    bodies_[body_index_].start(unit_.body, clicks.is_active ? clicks.centre_hz : 0.0, clicks.length_s);
    _tick_body(0.0);
}

void VoiceRenderer::_tick_body(double progress) {
    const double base_hz = unit_.body.is_following_pitch ? frequency_hz_ : unit_.body.base_hz;
    bodies_[body_index_].set_base_hz(semitones_to_hz(base_hz, unit_.body.bend_semitones * progress));
}

void VoiceRenderer::_apply_body(float* output, int samples) {
    const auto dry = static_cast<float>(std::clamp(unit_.body.dry_level, 0.0, 1.0));
    const bool has_clicks = unit_.clicks.is_active;
    for (int sample = 0; sample < samples; ++sample) {
        const auto index = static_cast<std::size_t>(sample);
        body_tone_[index] = has_clicks ? output[sample] - click_buffer_[index] : output[sample];
        output[sample] *= dry;
    }
    bodies_[body_index_].render(body_tone_.data(), has_clicks ? click_buffer_.data() : nullptr, output, samples);
    bodies_[1 - body_index_].render(nullptr, nullptr, output, samples);
}

void VoiceRenderer::_start_clicks_and_second() {
    _start_body();
    if (unit_.creak.is_active) {
        creak_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_CREAK));
        creak_.start(unit_.creak, unit_.contour.duration_s);
    }
    if (unit_.clicks.is_active) {
        clicks_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_CLICKS));
        clicks_.set_rate_hz(frequency_hz_);
        clicks_.start(unit_.clicks, unit_.contour.duration_s);
    }
    if (unit_.second.is_active) {
        second_contour_.start(unit_.second.contour, _stream_seed(seed_, start_count_, STREAM_SECOND_CONTOUR));
        second_bank_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_SECOND_BANK));
        second_bank_.reset_frequency(second_contour_.curve_hz());
        if (unit_.second.excitation_amount > 0.0) {
            second_excitation_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_SECOND_EXCITATION));
            second_excitation_.reset_frequency(second_contour_.curve_hz());
        }
        second_pulse_.prepare(sample_rate_);
        second_pulse_.reset_rate(unit_.second.pulse.rate_hz);
        if (unit_.second.clicks.is_active) {
            second_clicks_.prepare(sample_rate_, _stream_seed(seed_, start_count_, STREAM_SECOND_CLICKS));
            second_clicks_.set_rate_hz(second_contour_.curve_hz());
            second_clicks_.start(unit_.second.clicks, unit_.contour.duration_s);
        }
    }
}

bool VoiceRenderer::is_active() const { return is_active_; }

bool VoiceRenderer::is_ringing() const { return bodies_[0].is_ringing() || bodies_[1].is_ringing(); }

namespace {

// N9b listening (2026-12-14): a join takes longer the larger the interval, like a voice that has to
// travel: 40 ms between equal pitches plus 15 ms per semitone (an octave about 0.22 s), at most 0.3 s.
constexpr double JOIN_BASE_S = 0.04;
constexpr double JOIN_PER_SEMITONE_S = 0.015;
constexpr double JOIN_MAX_S = 0.3;
// Gaps shorter than this keep the voice on and dip instead; 30 ms is about where a gap is heard as one.
constexpr double CONTINUOUS_GAP_S = 0.03;
// The old call covers half the interval in its last part, the new one comes in over the other half.
constexpr double GLIDE_OUT_SHARE = 0.5;
// The glide-out takes at most this part of the old call, so short calls keep their own shape.
constexpr double MAX_GLIDE_OUT_FRACTION = 0.4;

// Smooth 0..1 ramp with zero slope at both ends.
double _smoothstep(double position) { return position * position * (3.0 - 2.0 * position); }

double _towards(double from, double to, double weight) { return from + (to - from) * weight; }

// Pitch of a contour's curve at normalised time `time` (no vibrato or jitter).
double _curve_hz(const ContourSettings& contour, double time) {
    return semitones_to_hz(contour.base_hz, contour_semitones(contour, time));
}

}  // namespace

void VoiceRenderer::connect(const Unit& unit, double transpose_octaves, double time_scale, double dip_db, double gap_s) {
    if (!is_active_) return start(unit, transpose_octaves);
    pending_unit_ = _transposed(unit, transpose_octaves);
    const double ratio = _curve_hz(pending_unit_.contour, 0.0) / _curve_hz(unit_.contour, 1.0);
    const double interval = std::abs(12.0 * std::log2(ratio));
    const double total = std::min(JOIN_BASE_S + JOIN_PER_SEMITONE_S * interval, JOIN_MAX_S) * time_scale;
    glide_out_s_ = std::min(0.5 * total, MAX_GLIDE_OUT_FRACTION * unit_.contour.duration_s);
    glide_out_ratio_ = std::pow(ratio, GLIDE_OUT_SHARE);
    transition_s_ = std::max(0.5 * total, 1e-3);
    is_glide_out_ = !is_released_;
    is_connect_pending_ = !is_released_ && gap_s < CONTINUOUS_GAP_S;
    transition_dip_ = is_connect_pending_ ? std::pow(10.0, dip_db / 20.0) : 1.0;
    has_glide_in_ = true;
}

void VoiceRenderer::start_joined(const Unit& unit, double transpose_octaves) {
    const bool is_gliding_in = has_glide_in_;
    if (is_gliding_in) _keep_join_origin();
    const double glide_in_s = transition_s_;
    start(unit, transpose_octaves);
    if (!is_gliding_in) return;
    pending_unit_ = unit_;
    transition_s_ = glide_in_s;
    transition_dip_ = 1.0;
    transition_position_ = 0.0;
    frequency_hz_ = from_hz_;
    oscillators_.reset_frequency(frequency_hz_);
    excitation_.reset_frequency(frequency_hz_);
}

bool VoiceRenderer::is_connect_pending() const { return is_connect_pending_; }

void VoiceRenderer::_keep_join_origin() {
    from_hz_ = frequency_hz_;
    from_pulse_ = unit_.pulse;
    from_noise_level_ = unit_.noise.level;
    from_noise_pulse_depth_ = unit_.noise.pulse_depth;
    from_tilt_db_ = unit_.spectrum.tilt_db_per_octave;
}

void VoiceRenderer::_join_pending() {
    _keep_join_origin();
    unit_ = pending_unit_;
    is_connect_pending_ = false;
    is_glide_out_ = false;
    has_glide_in_ = false;
    ++start_count_;
    contour_.start(unit_.contour, _stream_seed(seed_, start_count_, STREAM_CONTOUR));
    _start_clicks_and_second();
    transition_position_ = 0.0;
}

double VoiceRenderer::_apply_glide_out() {
    if (!is_glide_out_) return 1.0;
    const double into = contour_.elapsed_s() - (unit_.contour.duration_s - glide_out_s_);
    if (into <= 0.0) return 1.0;
    const double weight = _smoothstep(std::min(into / glide_out_s_, 1.0));
    frequency_hz_ *= std::pow(glide_out_ratio_, weight);
    // The level falls into the join on a quarter sine and rises out of it on the glide-in.
    return 1.0 - (1.0 - transition_dip_) * std::sin(0.5 * std::numbers::pi * weight);
}

double VoiceRenderer::_apply_transition(PulseSettings& pulse, double tick_s) {
    if (transition_position_ >= 1.0) return 1.0;
    const double weight = _smoothstep(transition_position_);
    // Glide in semitones (geometric), so up and down joins sound alike.
    frequency_hz_ = from_hz_ * std::pow(frequency_hz_ / from_hz_, weight);
    pulse.rate_hz = _towards(from_pulse_.rate_hz, pulse.rate_hz, weight);
    pulse.depth = _towards(from_pulse_.depth, pulse.depth, weight);
    unit_.noise.level = _towards(from_noise_level_, pending_unit_.noise.level, weight);
    unit_.noise.pulse_depth = _towards(from_noise_pulse_depth_, pending_unit_.noise.pulse_depth, weight);
    unit_.spectrum.tilt_db_per_octave = _towards(from_tilt_db_, pending_unit_.spectrum.tilt_db_per_octave, weight);
    transition_position_ = std::min(transition_position_ + tick_s / transition_s_, 1.0);
    return 1.0 - (1.0 - transition_dip_) * std::cos(0.5 * std::numbers::pi * transition_position_);
}

void VoiceRenderer::_set_dip(double level) {
    if (level >= 1.0 && std::abs(dip_gain_ - 1.0f) < 1e-4f) {
        dip_gain_ = 1.0f;   // outside a join: exactly full level, so unjoined calls stay bit-identical
        dip_gain_step_ = 0.0f;
        return;
    }
    dip_gain_step_ = (static_cast<float>(level) - dip_gain_) / static_cast<float>(CONTROL_BLOCK_SIZE);
}
void VoiceRenderer::_tick_sources() {
    excitation_amount_ = std::clamp(unit_.excitation.amount, 0.0, 1.0);
    if (excitation_amount_ < 1.0) {
        // A bank that sat out ticks at amount 1 restarts its ramp at the current pitch, no sweep in.
        if (!is_bank_current_) oscillators_.reset_frequency(frequency_hz_);
        oscillators_.set_block(unit_.spectrum, frequency_hz_, CONTROL_BLOCK_SIZE, course_.gains());
    }
    is_bank_current_ = excitation_amount_ < 1.0;
    if (excitation_amount_ > 0.0) {
        if (!is_excitation_current_) excitation_.reset_frequency(frequency_hz_);
        excitation_.set_block(unit_.spectrum, unit_.excitation, frequency_hz_, CONTROL_BLOCK_SIZE, course_.gains());
    }
    is_excitation_current_ = excitation_amount_ > 0.0;
}

void VoiceRenderer::_tick_courses(double progress, bool is_start) {
    course_.advance(unit_.spectrum.course, progress);
    const auto level = static_cast<float>(course_.level());
    if (is_start) voice_level_ = level;
    voice_level_step_ = (level - voice_level_) / static_cast<float>(CONTROL_BLOCK_SIZE);
    if (!unit_.second.is_active) return;
    second_course_.advance(unit_.second.spectrum.course, progress);
    // N22d: the second voice's own repetition gaps gate it as they gate the first voice.
    const double gate = second_contour_.gate();
    const float gain = static_cast<float>(std::pow(10.0, unit_.second.level_db / 20.0) * second_course_.level() * gate);
    const bool is_gated = unit_.second.contour.repeat_gap > 0.0;
    // Without a course or gate the gain is set at once, as before N12d.
    if (is_start || (second_course_.gains() == nullptr && !is_gated)) second_gain_ = gain;
    second_gain_step_ = (gain - second_gain_) / static_cast<float>(CONTROL_BLOCK_SIZE);
}

void VoiceRenderer::_control_tick() {
    const double tick_s = control_block_seconds(sample_rate_);
    if (is_connect_pending_ && contour_.elapsed_s() >= unit_.contour.duration_s) _join_pending();
    frequency_hz_ = contour_.advance(tick_s);
    double dip = _apply_glide_out();
    const double duration = std::max(unit_.contour.duration_s, 1e-6);
    const double progress = std::min(contour_.elapsed_s() / duration, 1.0);

    PulseSettings pulse = unit_.pulse;
    if (unit_.pulse_rate_end_hz >= 0.0) {
        pulse.rate_hz += (unit_.pulse_rate_end_hz - unit_.pulse.rate_hz) * progress;
    }
    dip = std::min(dip, _apply_transition(pulse, tick_s));
    _set_dip(dip * contour_.gate());
    _tick_courses(progress, is_course_fresh_);
    is_course_fresh_ = false;
    _tick_sources();
    if (unit_.clicks.is_rate_from_pitch) clicks_.set_rate_hz(frequency_hz_);
    if (unit_.second.is_active) {
        const double second_hz = second_contour_.advance(tick_s);
        second_bank_.set_block(unit_.second.spectrum, second_hz, CONTROL_BLOCK_SIZE, second_course_.gains());
        if (unit_.second.excitation_amount > 0.0) {
            second_excitation_.set_block(unit_.second.spectrum, unit_.excitation, second_hz, CONTROL_BLOCK_SIZE, second_course_.gains());
        }
        if (_is_second_pulsed()) second_pulse_.set_block(unit_.second.pulse, CONTROL_BLOCK_SIZE);
        if (unit_.second.clicks.is_rate_from_pitch) second_clicks_.set_rate_hz(second_hz);
    }
    noise_pulse_.align_to(pulse_);
    noise_pulse_.set_spread(unit_.noise.pulse_spread_db);
    noise_pulse_.set_block({pulse.rate_hz, unit_.noise.pulse_shape, unit_.noise.pulse_depth}, CONTROL_BLOCK_SIZE);
    pulse_.set_block(pulse, CONTROL_BLOCK_SIZE);
    NoiseSettings noise = unit_.noise;
    if (course_.gains() != nullptr) noise.level *= course_.level();   // the voice's breath follows it
    if (noise.level_course.count > 0) noise.level *= std::pow(10.0, course_db(noise.level_course, progress) / 20.0);
    if (noise.band_octaves.count > 0) {
        const double shift = std::exp2(course_db(noise.band_octaves, progress));
        noise.band_ratio *= shift;
        noise.band_hz *= shift;
    }
    noise_.set_block(noise, frequency_hz_);
    formants_.set_progress(unit_.formants, progress);
    if (unit_.body.is_active) _tick_body(progress);
    coupling_gain_ = pitch_coupling_gain(frequency_hz_, unit_.contour.base_hz, unit_.envelope.pitch_coupling_db_per_octave);

    if (!is_released_ && !is_connect_pending_ && contour_.elapsed_s() >= duration) {
        envelope_.release();
        is_released_ = true;
    }
}

void VoiceRenderer::_render_sources(float* output, int samples) {
    if (excitation_amount_ >= 1.0) {
        excitation_.render(output, samples);
        return;
    }
    oscillators_.render(output, samples);
    if (excitation_amount_ <= 0.0) return;
    excitation_.render(excitation_buffer_.data(), samples);
    const auto mix = static_cast<float>(excitation_amount_);
    for (int sample = 0; sample < samples; ++sample) {
        output[sample] += (excitation_buffer_[static_cast<std::size_t>(sample)] - output[sample]) * mix;
    }
}

bool VoiceRenderer::_is_second_pulsed() const {
    return unit_.second.pulse.depth > 0.0 && unit_.second.pulse.rate_hz > 0.0;
}

void VoiceRenderer::_render_second_sources(int samples) {
    second_bank_.render(second_buffer_.data(), samples);
    const auto mix = static_cast<float>(std::clamp(unit_.second.excitation_amount, 0.0, 1.0));
    if (mix <= 0.0f) return;
    second_excitation_.render(excitation_buffer_.data(), samples);
    for (std::size_t sample = 0; sample < static_cast<std::size_t>(samples); ++sample) {
        second_buffer_[sample] += (excitation_buffer_[sample] - second_buffer_[sample]) * mix;
    }
}

void VoiceRenderer::_add_second(float* output, int samples) {
    const auto& clicks = unit_.second.clicks;
    const float tone_level = clicks.is_active ? static_cast<float>(std::clamp(clicks.tone_level, 0.0, 1.0)) : 1.0f;
    if (tone_level > 0.0f) {
        _render_second_sources(samples);
    } else {
        std::fill(second_buffer_.begin(), second_buffer_.begin() + samples, 0.0f);   // clicks only
    }
    if (_is_second_pulsed()) second_pulse_.apply(second_buffer_.data(), samples);
    if (clicks.is_active) {
        std::fill(second_click_buffer_.begin(), second_click_buffer_.begin() + samples, 0.0f);
        second_clicks_.render(second_click_buffer_.data(), samples);
    }
    for (int sample = 0; sample < samples; ++sample) {
        const auto index = static_cast<std::size_t>(sample);
        const float click = clicks.is_active ? second_click_buffer_[index] : 0.0f;
        output[sample] += (second_buffer_[index] * tone_level + click) * second_gain_;
        second_gain_ += second_gain_step_;
    }
}

void VoiceRenderer::_add_noise(float* output, int samples) {
    if (unit_.noise.pulse_depth <= 0.0) return noise_.add_to(output, samples);
    std::fill(noise_buffer_.begin(), noise_buffer_.begin() + samples, 0.0f);
    noise_.add_to(noise_buffer_.data(), samples);
    noise_pulse_.apply(noise_buffer_.data(), samples);
    for (int sample = 0; sample < samples; ++sample) output[sample] += noise_buffer_[static_cast<std::size_t>(sample)];
}

void VoiceRenderer::_render_tone(float* output, int samples) {
    _render_sources(output, samples);
    if (course_.gains() != nullptr) {
        for (int sample = 0; sample < samples; ++sample) {
            output[sample] *= voice_level_;
            voice_level_ += voice_level_step_;
        }
    }
    if (unit_.second.is_active) _add_second(output, samples);
    pulse_.apply(output, samples);
    _add_noise(output, samples);
    formants_.process(output, samples);
}

void VoiceRenderer::_render_chunk_with_clicks(float* output, int samples) {
    const auto tone_level = static_cast<float>(std::clamp(unit_.clicks.tone_level, 0.0, 1.0));
    if (tone_level > 0.0f) {
        _render_tone(output, samples);
    } else {
        std::fill(output, output + samples, 0.0f);   // clicks only: the tone path is not computed
    }
    std::fill(click_buffer_.begin(), click_buffer_.begin() + samples, 0.0f);
    clicks_.render(click_buffer_.data(), samples);
    const float gain = static_cast<float>(coupling_gain_) * OUTPUT_GAIN * tone_level;
    // N7: discrete clicks carry their own Hann window, so they bypass the envelope, whose 20 ms
    // minimum attack would swallow a click at t = 0 (the first click of every coda). Burst pulses
    // fuse into a tone and keep the envelope.
    const bool is_click_enveloped = unit_.clicks.is_rate_from_pitch;
    for (int sample = 0; sample < samples; ++sample) {
        const float envelope = envelope_.next() * dip_gain_;
        dip_gain_ += dip_gain_step_;
        float& click = click_buffer_[static_cast<std::size_t>(sample)];
        if (is_click_enveloped) click *= envelope;
        output[sample] = output[sample] * gain * envelope + click;
    }
    if (is_released_ && envelope_.is_finished() && (is_click_enveloped || !clicks_.is_running())) {
        is_active_ = false;
    }
}

void VoiceRenderer::_render_chunk_with_creak(float* output, int samples) {
    const auto tone_level = static_cast<float>(std::clamp(unit_.creak.tone_level, 0.0, 1.0));
    if (tone_level > 0.0f) {
        _render_call(output, samples);
        for (int sample = 0; sample < samples; ++sample) output[sample] *= tone_level;
    } else {
        std::fill(output, output + samples, 0.0f);   // creak only: the tone path is not computed
        if (is_released_) is_active_ = false;
    }
    creak_.render(output, samples);
    is_active_ = is_active_ || creak_.is_running();
}

void VoiceRenderer::_render_chunk(float* output, int samples) {
    if (unit_.creak.is_active) return _render_chunk_with_creak(output, samples);
    _render_call(output, samples);
}

void VoiceRenderer::_render_call(float* output, int samples) {
    if (unit_.clicks.is_active) return _render_chunk_with_clicks(output, samples);
    _render_tone(output, samples);
    const float gain = static_cast<float>(coupling_gain_) * OUTPUT_GAIN;
    for (int sample = 0; sample < samples; ++sample) {
        output[sample] *= gain * (envelope_.next() * dip_gain_);
        dip_gain_ += dip_gain_step_;
    }
    if (is_released_ && envelope_.is_finished()) {
        is_active_ = false;
    }
}

void VoiceRenderer::render(float* output, int samples) {
    int done = 0;
    while (done < samples) {
        if (!is_active_) {
            std::fill(output + done, output + samples, 0.0f);
            for (ModalBody& body : bodies_) body.render(nullptr, nullptr, output + done, samples - done);
            return;
        }
        if (clock_.is_at_tick()) {
            _control_tick();
        }
        const int chunk = std::min(samples - done, clock_.samples_to_next_tick());
        _render_chunk(output + done, chunk);
        if (unit_.body.is_active) {
            _apply_body(output + done, chunk);
        } else {
            for (ModalBody& body : bodies_) body.render(nullptr, nullptr, output + done, chunk);
        }
        clock_.advance(chunk);
        done += chunk;
    }
}

}  // namespace whale_engine
