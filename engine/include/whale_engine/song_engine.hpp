// Complete song signal path for one whale (plans E20/E21): WhaleVoice → OceanEnvironment
// (fed by the voice's reverb send) → Ambience or, for a profile in the air with wind, Wind →
// OutputSafety, stereo out. The ocean starts from the
// profile's environment values unless set() overrides them. Shared by the renderer, the
// system tests and later the plugin. Block-size independent, no allocation after prepare().
#pragma once

#include <whale_engine/ambience.hpp>
#include <whale_engine/ocean_environment.hpp>
#include <whale_engine/output_safety.hpp>
#include <whale_engine/whale_voice.hpp>
#include <whale_engine/wind.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace whale_engine {

struct SongEngineSettings {
    VoiceSettings voice{};
    bool uses_profile_environment = true;   // false: `ocean` below instead of the profile's
    OceanSettings ocean{};
    AmbienceSettings ambience{};   // wobble level; -120 dB = off
    std::optional<double> wind_db{};     // N18, heard in the air only; unset: the profile's
    std::optional<double> wind_gust{};   // N18; unset: the profile's
    LowCut low_cut = LowCut::off;
};

class SongEngine {
public:
    // `max_block` sizes the send buffer; longer render() calls are split into chunks.
    void prepare(double sample_rate, std::uint64_t seed, int max_block);
    void set(const SongEngineSettings& settings);
    // Audio thread: profile for the next unit (see WhaleVoice::set_profile).
    void set_profile(const Profile* profile);
    // Audio thread: see WhaleVoice::trigger_theme.
    void trigger_theme(std::size_t theme) { voice_.trigger_theme(theme); }
    // Writes (overwrites) `samples` of stereo output.
    void render(float* left, float* right, int samples);

    [[nodiscard]] const WhaleVoice& voice() const { return voice_; }

private:
    void _apply_ocean();
    // N18: wind in the air, the sea's ambience otherwise (and in the air without wind).
    void _apply_atmosphere();
    void _render_chunk(float* left, float* right, int count);

    SongEngineSettings settings_{};
    const Profile* profile_ = nullptr;
    WhaleVoice voice_{};
    OceanEnvironment ocean_{};
    Ambience ambience_{};
    Wind wind_{};
    OutputSafety safety_{};
    std::vector<float> send_;
};

}  // namespace whale_engine
