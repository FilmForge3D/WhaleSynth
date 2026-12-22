// Plays a whole autoplayer scene: animals (WhaleGroup) → microphones (MicrophoneMix) → level →
// OutputSafety, stereo out. Shared by the app and the offline renderer. Internally it works in
// control blocks, so the output does not depend on the host block size. Everything after prepare()
// belongs to the audio thread; no allocation after prepare().
#pragma once

#include <whale_engine/microphone_mix.hpp>
#include <whale_engine/output_safety.hpp>
#include <whale_engine/scene.hpp>
#include <whale_engine/whale_group.hpp>

#include <array>
#include <span>

namespace whale_engine {

class SceneEngine {
public:
    // `library`: every profile a scene may name; it must outlive the engine.
    void prepare(double sample_rate, std::span<const Profile* const> library);
    // Fades the current animals out and starts `scene`; groups with an unknown profile are skipped.
    void load(const Scene& scene);
    void set_controls(const SceneControls& controls);
    void set_microphones(const MicrophoneMixSettings& settings);
    // Animals: add, remove, move, mute.
    [[nodiscard]] WhaleGroup& animals() { return animals_; }
    [[nodiscard]] const WhaleGroup& animals() const { return animals_; }
    // Writes (overwrites) `samples` of stereo output.
    void render(float* left, float* right, int samples);
    // Lets the animals swim and fade for `samples` while the sound stands still; render() goes on from there.
    void move_silently(int samples);

private:
    void _render_block();

    std::span<const Profile* const> library_{};
    WhaleGroup animals_{};
    MicrophoneMix mix_{};
    OutputSafety safety_{};
    double level_ = 1.0;          // linear, glides to its target
    double level_target_ = 1.0;
    double level_share_ = 1.0;    // per sample
    std::array<float, CONTROL_BLOCK_SIZE> left_{};
    std::array<float, CONTROL_BLOCK_SIZE> right_{};
    int read_ = CONTROL_BLOCK_SIZE;   // position in the buffered block; at the end = empty
    int silent_samples_ = 0;          // moved so far within the current control block
};

}  // namespace whale_engine
