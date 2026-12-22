// Amplitude envelope of one unit (synthesis §2.6): soft attack (20–300 ms) on a
// sine-squared curve, sustain at 1, long exponential release. A separate helper couples the
// level to the pitch (higher = a little louder), like a natural vocal tract.
#pragma once

namespace whale_engine {

// Envelope times of a unit.
struct EnvelopeSettings {
    double attack_s = 0.08;    // synthesis §2.6: 20–300 ms
    double release_s = 0.6;    // time to fall by 60 dB
    double pitch_coupling_db_per_octave = 1.5;
};

// Attack–sustain–release envelope, one value per sample.
class Envelope {
public:
    // Sets the sample rate and goes idle at level 0.
    void prepare(double sample_rate);

    // Starts the attack from the current level (no jump if retriggered while sounding).
    void start(const EnvelopeSettings& settings);

    // Starts the release from the current level.
    void release();

    // Next envelope value 0..1.
    float next();

    // True once the release has fallen below −80 dB (the voice may stop).
    bool is_finished() const;

    // Current level without advancing.
    double level() const;

private:
    enum class Stage : unsigned char { idle, attack, sustain, release };

    double sample_rate_ = 48000.0;
    Stage stage_ = Stage::idle;
    double level_ = 0.0;
    double attack_from_ = 0.0;
    double attack_position_ = 0.0;   // 0..1 through the attack
    double attack_step_ = 0.0;
    double release_factor_ = 0.0;
};

// Gain for pitch coupling: `coupling_db_per_octave` per octave above (or below) `reference_hz`.
double pitch_coupling_gain(double frequency_hz, double reference_hz, double coupling_db_per_octave);

}  // namespace whale_engine
