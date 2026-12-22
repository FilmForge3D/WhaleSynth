// NoiseSource implementation.
#include <whale_engine/noise.hpp>

#include <algorithm>
#include <cstddef>

namespace whale_engine {

namespace {

// Pink: Paul Kellet's refined filter (musicdsp.org #76), accurate to ±0.05 dB above 9 Hz at
// 44.1 kHz. The constants are his; 0.11 brings the sum back to roughly unit range.
constexpr double PINK_SCALE = 0.11;
// Brown: leaky integrator; 0.02 step and 0.998 leak keep it near ±1 with a −6 dB/octave
// slope above ~15 Hz at 48 kHz (corner = (1 − 0.998)·fs / 2π). Scale 3.5 measured to unit range.
constexpr double BROWN_STEP = 0.02;
constexpr double BROWN_LEAK = 0.998;
constexpr double BROWN_SCALE = 3.5;

}  // namespace

void NoiseSource::prepare(double sample_rate, std::uint64_t seed) {
    random_ = Random(seed);
    for (StateVariableFilter& band : bands_) band.prepare(sample_rate);
    std::fill(std::begin(pink_), std::end(pink_), 0.0);
    brown_ = 0.0;
}

void NoiseSource::set_block(const NoiseSettings& settings, double pitch_hz) {
    settings_ = settings;
    settings_.band_order = std::clamp(settings.band_order, 1, MAX_NOISE_BAND_ORDER);
    const double centre = settings.follows_pitch ? pitch_hz * settings.band_ratio : settings.band_hz;
    for (StateVariableFilter& band : bands_) band.set(centre, settings.band_quality);
}

float NoiseSource::next_raw(NoiseColor color) {
    const double white = random_.uniform(-1.0, 1.0);
    switch (color) {
        case NoiseColor::pink: {
            pink_[0] = 0.99886 * pink_[0] + white * 0.0555179;
            pink_[1] = 0.99332 * pink_[1] + white * 0.0750759;
            pink_[2] = 0.96900 * pink_[2] + white * 0.1538520;
            pink_[3] = 0.86650 * pink_[3] + white * 0.3104856;
            pink_[4] = 0.55000 * pink_[4] + white * 0.5329522;
            pink_[5] = -0.7616 * pink_[5] - white * 0.0168980;
            const double sum = pink_[0] + pink_[1] + pink_[2] + pink_[3] + pink_[4] + pink_[5] + pink_[6] + white * 0.5362;
            pink_[6] = white * 0.115926;
            return static_cast<float>(sum * PINK_SCALE);
        }
        case NoiseColor::brown:
            brown_ = BROWN_LEAK * brown_ + BROWN_STEP * white;
            return static_cast<float>(brown_ * BROWN_SCALE);
        case NoiseColor::white:
            break;
    }
    return static_cast<float>(white);
}

void NoiseSource::add_to(float* output, int samples) {
    if (settings_.level <= 0.0) {
        return;
    }
    const float level = static_cast<float>(settings_.level);
    for (int sample = 0; sample < samples; ++sample) {
        float value = next_raw(settings_.color);
        if (settings_.is_band_limited) {
            for (int pass = 0; pass < settings_.band_order; ++pass) value = bands_[static_cast<std::size_t>(pass)].process(value).band;
        }
        output[sample] += level * value;
    }
}

}  // namespace whale_engine
