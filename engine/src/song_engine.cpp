// Song engine: voice, shared ocean and output safety in series.
#include <whale_engine/song_engine.hpp>

#include <algorithm>

namespace whale_engine {

namespace {

constexpr std::uint64_t VOICE_STREAM = 31;
constexpr std::uint64_t OCEAN_STREAM = 32;
constexpr std::uint64_t AMBIENCE_STREAM = 33;
constexpr std::uint64_t WIND_STREAM = 34;

}  // namespace

void SongEngine::prepare(double sample_rate, std::uint64_t seed, int max_block) {
    voice_.prepare(sample_rate, Random::for_stream(seed, VOICE_STREAM).next_bits());
    ocean_.prepare(sample_rate, Random::for_stream(seed, OCEAN_STREAM).next_bits());
    ambience_.prepare(sample_rate, Random::for_stream(seed, AMBIENCE_STREAM).next_bits());
    wind_.prepare(sample_rate, Random::for_stream(seed, WIND_STREAM).next_bits());
    safety_.prepare(sample_rate);
    send_.assign(static_cast<std::size_t>(max_block), 0.0F);
    set(settings_);
}

void SongEngine::set(const SongEngineSettings& settings) {
    settings_ = settings;
    voice_.set(settings.voice);
    _apply_atmosphere();
    safety_.set_low_cut(settings.low_cut);
    _apply_ocean();
}

void SongEngine::set_profile(const Profile* profile) {
    voice_.set_profile(profile);
    if (profile == profile_) return;
    profile_ = profile;
    _apply_ocean();
    _apply_atmosphere();
}

void SongEngine::_apply_atmosphere() {
    const EnvironmentSettings environment = profile_ != nullptr ? profile_->environment : EnvironmentSettings{};
    WindSettings wind{settings_.wind_db.value_or(environment.wind_db), settings_.wind_gust.value_or(environment.wind_gust)};
    if (environment.medium != Medium::air) wind.level_db = WIND_SILENT_DB;
    AmbienceSettings ambience = settings_.ambience;
    if (wind.level_db > WIND_SILENT_DB) ambience.level_db = AMBIENCE_SILENT_DB;
    wind_.set(wind);
    ambience_.set(ambience);
}

void SongEngine::_apply_ocean() {
    if (!settings_.uses_profile_environment || profile_ == nullptr) {
        ocean_.set(settings_.ocean);
        return;
    }
    OceanSettings ocean = settings_.ocean;
    const EnvironmentSettings& environment = profile_->environment;
    ocean.reverb_s = environment.reverb_s;
    ocean.noise_bed = environment.noise_bed;
    ocean.noise_color = environment.noise_color;
    ocean_.set(ocean);
}

void SongEngine::render(float* left, float* right, int samples) {
    for (int done = 0; done < samples;) {
        const int count = std::min(samples - done, static_cast<int>(send_.size()));
        _render_chunk(left + done, right + done, count);
        done += count;
    }
}

void SongEngine::_render_chunk(float* left, float* right, int count) {
    std::fill(left, left + count, 0.0F);
    std::fill(right, right + count, 0.0F);
    std::fill(send_.begin(), send_.begin() + count, 0.0F);
    voice_.render(left, right, send_.data(), count);
    for (int index = 0; index < count; ++index) {
        ocean_.process(send_[static_cast<std::size_t>(index)], left[index], right[index]);
    }
    ambience_.process(left, right, count);
    wind_.process(left, right, count);
    for (int index = 0; index < count; ++index) safety_.process(left[index], right[index]);
}

}  // namespace whale_engine
