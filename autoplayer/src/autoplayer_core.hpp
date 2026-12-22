// Everything of the autoplayer without a picture: the profiles and scenes, the scene engine, and the
// hand-over between the window (message thread) and the audio device (audio thread). The window
// sends commands through a lock-free queue and reads a copy of the animals' state. Without an audio
// device the window drives the engine itself, so the scene stays alive.
#pragma once

#include <whale_engine/scene_engine.hpp>

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace walsynth_autoplayer {

class AutoplayerCore : public juce::AudioIODeviceCallback {
public:
    AutoplayerCore();

    // Message thread. Profiles and the shipped scenes never change after the constructor.
    [[nodiscard]] const std::vector<whale_engine::Profile>& profiles() const { return profiles_; }
    [[nodiscard]] const std::vector<whale_engine::Scene>& scenes() const { return scenes_; }
    void load_scene(std::size_t index);
    // Plays a scene that is not one of the shipped ones.
    void play(const whale_engine::Scene& scene);
    // `base` (name, seed, level, theme) with the animals, controls and microphones as they are now.
    [[nodiscard]] whale_engine::Scene present_scene(whale_engine::Scene base) const;
    void add(std::size_t profile, double distance);
    void remove(std::uint32_t id);
    // While dragging; place() ends it.
    void hold(std::uint32_t id, double distance);
    void place(std::uint32_t id, double distance);
    void set_muted(std::uint32_t id, bool is_muted);
    // Lets all animals go; controls and microphones stay.
    void clear();
    // Brings `animals` (an earlier animals()) back in their groups, muted ones muted.
    void restore(const std::vector<whale_engine::AnimalState>& animals);
    void set_controls(const whale_engine::SceneControls& controls);
    [[nodiscard]] const whale_engine::SceneControls& controls() const { return controls_; }
    void set_microphone(whale_engine::Medium medium, bool is_on);
    [[nodiscard]] bool is_microphone_on(whale_engine::Medium medium) const;
    // Fades the sound out and holds the song in place, or lets it go on; the animals keep swimming.
    void set_paused(bool is_paused) { is_paused_ = is_paused; }
    [[nodiscard]] bool is_paused() const { return is_paused_; }

    // Copy of the animals as of the last audio block, leaving ones included.
    [[nodiscard]] std::vector<whale_engine::AnimalState> animals() const;
    // Runs the engine for `seconds` without sound; only while no audio device calls back.
    void run_without_device(double seconds);

    // Audio thread: overwrites `samples` of stereo output.
    void render(float* left, float* right, int samples);

    void audioDeviceIOCallbackWithContext(const float* const* input, int input_channels, float* const* output, int output_channels,
                                          int samples, const juce::AudioIODeviceCallbackContext& context) override;
    // Called before the first callback of a device; prepares the engine again when its rate differs.
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}
    // Same scene and animals at another sample rate; never while the audio thread renders.
    void set_sample_rate(double sample_rate);

private:
    enum class CommandKind : std::uint8_t { load, clear, add, add_group, remove, hold, place, mute, controls, microphones };
    struct Command {
        CommandKind kind = CommandKind::load;
        std::uint32_t id = 0;
        std::size_t index = 0;   // profile
        const whale_engine::Scene* scene = nullptr;
        double distance = 0.0;
        int count = 0;           // add_group
        std::uint32_t muted = 0; // add_group: bit per place
        bool is_on = false;
        whale_engine::SceneControls controls{};
        whale_engine::MicrophoneMixSettings microphones{};
    };
    static constexpr int QUEUE_SIZE = 1024;   // many seconds of dragging without a single audio block

    void _send(const Command& command);
    void _execute(const Command& command);
    void _execute_waiting();
    void _start(const whale_engine::Scene& scene);
    void _load(const whale_engine::Scene& scene);
    void _publish();
    void _render_faded(float* left, float* right, int samples);

    std::vector<whale_engine::Profile> profiles_;
    std::vector<const whale_engine::Profile*> library_;
    std::vector<whale_engine::Scene> scenes_;
    // Every scene given to play(); kept, because the audio thread may still read it.
    std::vector<std::unique_ptr<const whale_engine::Scene>> played_;
    whale_engine::SceneControls controls_{};
    whale_engine::MicrophoneMixSettings microphones_{};
    std::atomic<bool> is_paused_{false};
    juce::AbstractFifo queue_{QUEUE_SIZE};
    std::array<Command, QUEUE_SIZE> commands_{};

    // Audio thread.
    whale_engine::SceneEngine engine_{};
    double sample_rate_ = 48000.0;
    double pause_gain_ = 1.0;
    const whale_engine::Scene* scene_ = nullptr;
    const whale_engine::Scene* waiting_scene_ = nullptr;   // until enough animals of earlier scenes have faded
    std::vector<float> spare_left_;                // for mono devices and running without a device
    std::vector<float> spare_right_;

    juce::SpinLock snapshot_lock_;
    std::array<whale_engine::AnimalState, whale_engine::MAX_ANIMAL_RECORDS> snapshot_{};
    std::size_t snapshot_count_ = 0;
};

}  // namespace walsynth_autoplayer
