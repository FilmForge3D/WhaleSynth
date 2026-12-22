// Topology-preserving-transform state-variable filter (Zavalishin, "The Art of VA Filter
// Design", ch. 4; Simper's form). Stays stable under fast cutoff modulation because the
// states carry energy, not coefficients. Delivers low-, band- and high-pass at once.
#pragma once

namespace whale_engine {

// All three outputs of one filter step.
struct FilterOutputs {
    float low = 0.0f;
    float band = 0.0f;   // unity gain at the centre frequency (normalised band-pass)
    float high = 0.0f;
};

// Second-order TPT state-variable filter.
class StateVariableFilter {
public:
    // Sets the sample rate and clears the state.
    void prepare(double sample_rate);

    // Sets centre/cutoff frequency (clamped below Nyquist) and resonance `quality` (> 0).
    void set(double frequency_hz, double quality);

    // Clears the internal state.
    void reset();

    // Filters one sample.
    FilterOutputs process(float input);

private:
    double sample_rate_ = 48000.0;
    double gain_ = 0.0;      // g = tan(pi·f/fs)
    double damping_ = 1.0;   // k = 1/Q
    double coefficient_ = 0.0;
    double state_one_ = 0.0;
    double state_two_ = 0.0;
};

// In the header so that the per-sample loops inline it: a resonator source runs over 60 of them.
inline FilterOutputs StateVariableFilter::process(float input) {
    const double high = (input - (damping_ + gain_) * state_one_ - state_two_) * coefficient_;
    const double band = gain_ * high + state_one_;
    const double low = gain_ * band + state_two_;
    state_one_ = gain_ * high + band;
    state_two_ = gain_ * band + low;
    return {static_cast<float>(low), static_cast<float>(damping_ * band), static_cast<float>(high)};
}

}  // namespace whale_engine
