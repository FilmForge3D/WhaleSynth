// Microphone mix: per bus voices + reverb + trimmed ambience, times the switch fade.
#include <whale_engine/microphone_mix.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

constexpr std::uint64_t REVERB_STREAM = 41;   // + medium
constexpr std::uint64_t AMBIENCE_STREAM = 43;
constexpr std::uint64_t WIND_STREAM = 44;
constexpr std::uint64_t WAVES_STREAM = 45;
constexpr std::size_t WATER = static_cast<std::size_t>(Medium::water);
constexpr std::size_t AIR = static_cast<std::size_t>(Medium::air);

double _trim_gain(double trim_db) { return trim_db <= AMBIENCE_TRIM_OFF_DB ? 0.0 : std::pow(10.0, trim_db / 20.0); }

}  // namespace

void MicrophoneMix::Fade::aim(double new_target, double samples) {
    if (new_target == target) return;
    target = new_target;
    step = (target - value) / std::max(samples, 1.0);
}

double MicrophoneMix::Fade::next() {
    if (value == target) return value;
    value += step;
    if ((step > 0.0) == (value > target) || value == target) value = target;
    return value;
}

void MicrophoneMix::prepare(double sample_rate, std::uint64_t seed, int max_block) {
    sample_rate_ = sample_rate;
    for (std::size_t medium = 0; medium < channels_.size(); ++medium) {
        Channel& channel = channels_[medium];
        for (auto* buffer : {&channel.left, &channel.right, &channel.send, &channel.ambience_left, &channel.ambience_right}) {
            buffer->assign(static_cast<std::size_t>(max_block), 0.0F);
        }
        channel.reverb.prepare(sample_rate, Random::for_stream(seed, REVERB_STREAM + medium).next_bits());
    }
    ambience_.prepare(sample_rate, Random::for_stream(seed, AMBIENCE_STREAM).next_bits());
    wind_.prepare(sample_rate, Random::for_stream(seed, WIND_STREAM).next_bits());
    waves_.prepare(sample_rate, Random::for_stream(seed, WAVES_STREAM).next_bits());
    for (auto* buffer : {&surf_left_, &surf_right_}) buffer->assign(static_cast<std::size_t>(max_block), 0.0F);
    is_prepared_ = true;
    _aim(1.0);
    for (Channel& channel : channels_) {
        channel.microphone.value = channel.microphone.target;
        channel.ambience.value = channel.ambience.target;
    }
}

void MicrophoneMix::_aim(double fade_samples) {
    for (std::size_t medium = 0; medium < channels_.size(); ++medium) {
        const MicrophoneSettings& microphone = settings_.microphones[medium];
        channels_[medium].microphone.aim(microphone.is_on ? 1.0 : 0.0, fade_samples);
        channels_[medium].ambience.aim(_trim_gain(microphone.ambience_db), fade_samples);
    }
}

void MicrophoneMix::set(const MicrophoneMixSettings& settings) {
    settings_ = settings;
    if (is_prepared_) _aim(settings.fade_s * sample_rate_);
}

void MicrophoneMix::set_atmosphere(const AmbienceSettings& ambience, const WindSettings& wind, const WaveSettings& waves) {
    ambience_.set(ambience);
    wind_.set(wind);
    waves_.set(waves);
}

void MicrophoneMix::set_reverb(Medium medium, double seconds) {
    Channel& channel = channels_[static_cast<std::size_t>(medium)];
    if (channel.reverb_s == seconds) return;
    channel.reverb_s = seconds;
    OceanSettings settings;
    settings.reverb_s = seconds;
    channel.reverb.set(settings);
}

void MicrophoneMix::begin(int samples) {
    for (Channel& channel : channels_) {
        for (auto* buffer : {&channel.left, &channel.right, &channel.send, &channel.ambience_left, &channel.ambience_right}) {
            std::fill(buffer->begin(), buffer->begin() + samples, 0.0F);
        }
    }
    for (auto* buffer : {&surf_left_, &surf_right_}) std::fill(buffer->begin(), buffer->begin() + samples, 0.0F);
}

VoiceBus MicrophoneMix::bus(Medium medium) {
    Channel& channel = channels_[static_cast<std::size_t>(medium)];
    return {channel.left.data(), channel.right.data(), channel.send.data()};
}

void MicrophoneMix::finish(float* left, float* right, int samples) {
    ambience_.process(channels_[WATER].ambience_left.data(), channels_[WATER].ambience_right.data(), samples);
    wind_.process(channels_[AIR].ambience_left.data(), channels_[AIR].ambience_right.data(), samples);
    waves_.process({channels_[AIR].ambience_left.data(), channels_[AIR].ambience_right.data()}, {surf_left_.data(), surf_right_.data()},
                   {channels_[WATER].ambience_left.data(), channels_[WATER].ambience_right.data()}, samples);
    for (std::size_t index = 0; index < static_cast<std::size_t>(samples); ++index) {
        double sum_left = 0.0;
        double sum_right = 0.0;
        for (Channel& channel : channels_) {
            channel.reverb.process(channel.send[index], channel.left[index], channel.right[index]);
            const double switch_gain = channel.microphone.next();
            const double ambience_gain = channel.ambience.next();
            sum_left += switch_gain * (channel.left[index] + ambience_gain * channel.ambience_left[index]);
            sum_right += switch_gain * (channel.right[index] + ambience_gain * channel.ambience_right[index]);
        }
        const double surf_gain = channels_[WATER].microphone.value * channels_[AIR].microphone.value * channels_[AIR].ambience.value;
        sum_left += surf_gain * surf_left_[index];
        sum_right += surf_gain * surf_right_[index];
        left[index] = static_cast<float>(sum_left);
        right[index] = static_cast<float>(sum_right);
    }
}

}  // namespace whale_engine
