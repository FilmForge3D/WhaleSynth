// Envelope implementation.
#include <whale_engine/envelope.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// −80 dB: below the 24-bit noise floor of most playback chains after mixing.
constexpr double FINISHED_LEVEL = 1e-4;
// Synthesis §2.6 lower bound; shorter attacks would click.
constexpr double MIN_ATTACK_S = 0.02;
constexpr double MIN_RELEASE_S = 0.01;
// ln(1000): an exponential decays by 60 dB after release_s.
constexpr double LOG_SIXTY_DB = 6.907755278982137;

}  // namespace

double pitch_coupling_gain(double frequency_hz, double reference_hz, double coupling_db_per_octave) {
    if (frequency_hz <= 0.0 || reference_hz <= 0.0) {
        return 1.0;
    }
    return std::pow(10.0, coupling_db_per_octave * std::log2(frequency_hz / reference_hz) / 20.0);
}

void Envelope::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    stage_ = Stage::idle;
    level_ = 0.0;
}

void Envelope::start(const EnvelopeSettings& settings) {
    stage_ = Stage::attack;
    attack_from_ = level_;
    attack_position_ = 0.0;
    attack_step_ = 1.0 / (std::max(settings.attack_s, MIN_ATTACK_S) * sample_rate_);
    release_factor_ = std::exp(-LOG_SIXTY_DB / (std::max(settings.release_s, MIN_RELEASE_S) * sample_rate_));
}

void Envelope::release() {
    if (stage_ != Stage::idle) {
        stage_ = Stage::release;
    }
}

float Envelope::next() {
    switch (stage_) {
        case Stage::attack: {
            attack_position_ = std::min(1.0, attack_position_ + attack_step_);
            const double eased = std::sin(0.5 * std::numbers::pi * attack_position_);
            level_ = attack_from_ + (1.0 - attack_from_) * eased * eased;
            if (attack_position_ >= 1.0) {
                stage_ = Stage::sustain;
            }
            break;
        }
        case Stage::release:
            level_ *= release_factor_;
            if (level_ < FINISHED_LEVEL) {
                level_ = 0.0;
                stage_ = Stage::idle;
            }
            break;
        case Stage::sustain:
        case Stage::idle:
            break;
    }
    return static_cast<float>(level_);
}

bool Envelope::is_finished() const { return stage_ == Stage::idle; }

double Envelope::level() const { return level_; }

}  // namespace whale_engine
