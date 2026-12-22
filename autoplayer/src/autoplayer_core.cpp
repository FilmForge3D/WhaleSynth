// Autoplayer core: command queue in, snapshot out, scene engine in between.
#include "autoplayer_core.hpp"

#include <whale_profiles/profile_loader.hpp>
#include <whale_profiles/scene_loader.hpp>

#include <algorithm>
#include <string_view>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr double PAUSE_OUT_S = 2.0, PAUSE_IN_S = 3.0;
constexpr int SPARE_SAMPLES = 8192;   // longest stretch rendered at once
// Order in the scene menu; further scenes follow by file name.
constexpr std::array<std::string_view, 14> SCENE_ORDER = {"calm", "active", "single", "arctic", "antarctic", "norway", "azores", "hawaii", "monterey", "maine", "deep",
                                                          "upper_air", "dream", "nightmare"};

std::ptrdiff_t _scene_rank(const whale_engine::Scene& scene) {
    return std::ranges::find(SCENE_ORDER, scene.id) - SCENE_ORDER.begin();
}

// The animals of one group as they swim now.
struct PresentGroup {
    std::uint32_t id = 0;
    std::size_t profile = 0;
    int count = 0;
    double distance = 0.0;    // their middle, which is the group's anchor
    std::uint32_t muted = 0;  // bit per animal
};

std::vector<PresentGroup> _present_groups(std::span<const whale_engine::AnimalState> animals) {
    std::vector<PresentGroup> groups;
    for (const whale_engine::AnimalState& animal : animals) {
        if (animal.is_leaving) continue;
        auto group = std::ranges::find(groups, animal.group, &PresentGroup::id);
        if (group == groups.end()) group = groups.insert(groups.end(), {animal.group, animal.profile});
        if (animal.is_muted) group->muted |= 1U << group->count;
        ++group->count;
        group->distance += (animal.distance - group->distance) / group->count;
    }
    return groups;
}

}  // namespace

AutoplayerCore::AutoplayerCore() : spare_left_(SPARE_SAMPLES), spare_right_(SPARE_SAMPLES) {
    // The profile tests load every embedded profile and scene, so neither fails in practice.
    profiles_ = whale_profiles::load_embedded_library().profiles;
    jassert(!profiles_.empty());
    for (const whale_engine::Profile& profile : profiles_) library_.push_back(&profile);
    for (const std::string_view id : whale_profiles::embedded_scene_ids()) {
        whale_profiles::SceneResult result = whale_profiles::load_embedded_scene(id);
        jassert(result.scene.has_value());
        if (result.scene) scenes_.push_back(std::move(*result.scene));
    }
    std::ranges::stable_sort(scenes_, {}, _scene_rank);
    engine_.prepare(sample_rate_, library_);
}

void AutoplayerCore::_send(const Command& command) {
    // A full queue means nothing renders any more; then the command has nobody to reach.
    const auto scope = queue_.write(1);
    if (scope.blockSize1 > 0) commands_[static_cast<std::size_t>(scope.startIndex1)] = command;
    if (scope.blockSize2 > 0) commands_[static_cast<std::size_t>(scope.startIndex2)] = command;
}

void AutoplayerCore::load_scene(std::size_t index) { _start(scenes_[index]); }

void AutoplayerCore::play(const whale_engine::Scene& scene) { _start(*played_.emplace_back(std::make_unique<const whale_engine::Scene>(scene))); }

void AutoplayerCore::_start(const whale_engine::Scene& scene) {
    controls_ = scene.controls;
    microphones_ = scene.microphones;
    Command command;
    command.kind = CommandKind::load;
    command.scene = &scene;
    _send(command);
}

whale_engine::Scene AutoplayerCore::present_scene(whale_engine::Scene base) const {
    base.groups.clear();
    for (const PresentGroup& group : _present_groups(animals())) {
        base.groups.push_back({profiles_[group.profile].id, group.count, std::clamp(group.distance, 0.0, 1.0), group.muted});
    }
    base.controls = controls_;
    base.microphones = microphones_;
    return base;
}

void AutoplayerCore::clear() {
    Command command;
    command.kind = CommandKind::clear;
    _send(command);
}

void AutoplayerCore::restore(const std::vector<whale_engine::AnimalState>& animals) {
    for (const PresentGroup& group : _present_groups(animals)) {
        Command command;
        command.kind = CommandKind::add_group;
        command.index = group.profile;
        command.distance = group.distance;
        command.count = group.count;
        command.muted = group.muted;
        _send(command);
    }
}

void AutoplayerCore::add(std::size_t profile, double distance) {
    Command command;
    command.kind = CommandKind::add;
    command.index = profile;
    command.distance = distance;
    _send(command);
}

void AutoplayerCore::remove(std::uint32_t id) {
    Command command;
    command.kind = CommandKind::remove;
    command.id = id;
    _send(command);
}

void AutoplayerCore::hold(std::uint32_t id, double distance) {
    Command command;
    command.kind = CommandKind::hold;
    command.id = id;
    command.distance = distance;
    _send(command);
}

void AutoplayerCore::place(std::uint32_t id, double distance) {
    Command command;
    command.kind = CommandKind::place;
    command.id = id;
    command.distance = distance;
    _send(command);
}

void AutoplayerCore::set_muted(std::uint32_t id, bool is_muted) {
    Command command;
    command.kind = CommandKind::mute;
    command.id = id;
    command.is_on = is_muted;
    _send(command);
}

void AutoplayerCore::set_controls(const whale_engine::SceneControls& controls) {
    controls_ = controls;
    Command command;
    command.kind = CommandKind::controls;
    command.controls = controls;
    _send(command);
}

void AutoplayerCore::set_microphone(whale_engine::Medium medium, bool is_on) {
    microphones_.microphones[static_cast<std::size_t>(medium)].is_on = is_on;
    Command command;
    command.kind = CommandKind::microphones;
    command.microphones = microphones_;
    _send(command);
}

bool AutoplayerCore::is_microphone_on(whale_engine::Medium medium) const {
    return microphones_.microphones[static_cast<std::size_t>(medium)].is_on;
}

void AutoplayerCore::_load(const whale_engine::Scene& scene) {
    // Changing scenes faster than they fade: without room for a whole scene it would arrive incomplete.
    if (engine_.animals().animals().size() + whale_engine::MAX_SCENE_ANIMALS > whale_engine::MAX_ANIMAL_RECORDS) {
        engine_.animals().clear();
        waiting_scene_ = &scene;
        return;
    }
    waiting_scene_ = nullptr;
    scene_ = &scene;
    engine_.load(scene);
}

void AutoplayerCore::_execute(const Command& command) {
    whale_engine::WhaleGroup& animals = engine_.animals();
    switch (command.kind) {
        case CommandKind::load: _load(*command.scene); break;
        case CommandKind::clear: animals.clear(); break;
        case CommandKind::add_group: animals.add_group(command.index, command.count, command.distance, command.muted); break;
        case CommandKind::add: animals.add(command.index, command.distance); break;
        case CommandKind::remove: animals.remove(command.id); break;
        case CommandKind::hold: animals.hold(command.id, command.distance); break;
        case CommandKind::place: animals.place(command.id, command.distance); break;
        case CommandKind::mute: animals.set_muted(command.id, command.is_on); break;
        case CommandKind::controls: engine_.set_controls(command.controls); break;
        case CommandKind::microphones: engine_.set_microphones(command.microphones); break;
    }
}

void AutoplayerCore::_execute_waiting() {
    if (waiting_scene_) _load(*waiting_scene_);
    const auto scope = queue_.read(queue_.getNumReady());
    scope.forEach([this](int index) { _execute(commands_[static_cast<std::size_t>(index)]); });
}

void AutoplayerCore::_publish() {
    // The window is copying right now: it gets the next block's state.
    const juce::SpinLock::ScopedTryLockType lock(snapshot_lock_);
    if (!lock.isLocked()) return;
    const auto animals = std::as_const(engine_).animals().animals();
    std::ranges::copy(animals, snapshot_.begin());
    snapshot_count_ = animals.size();
}

std::vector<whale_engine::AnimalState> AutoplayerCore::animals() const {
    const juce::SpinLock::ScopedLockType lock(snapshot_lock_);
    return {snapshot_.begin(), snapshot_.begin() + static_cast<std::ptrdiff_t>(snapshot_count_)};
}

void AutoplayerCore::_render_faded(float* left, float* right, int samples) {
    engine_.render(left, right, samples);
    const double target = is_paused_ ? 0.0 : 1.0;
    if (pause_gain_ == target && target == 1.0) return;
    const double step = 1.0 / ((is_paused_ ? -PAUSE_OUT_S : PAUSE_IN_S) * sample_rate_);
    for (int index = 0; index < samples; ++index) {
        pause_gain_ = std::clamp(pause_gain_ + step, 0.0, 1.0);
        left[index] *= static_cast<float>(pause_gain_);
        right[index] *= static_cast<float>(pause_gain_);
    }
}

void AutoplayerCore::render(float* left, float* right, int samples) {
    const juce::ScopedNoDenormals no_denormals;
    _execute_waiting();
    if (is_paused_ && pause_gain_ == 0.0) {
        engine_.move_silently(samples);
        juce::FloatVectorOperations::clear(left, samples);
        juce::FloatVectorOperations::clear(right, samples);
    } else {
        _render_faded(left, right, samples);
    }
    _publish();
}

void AutoplayerCore::run_without_device(double seconds) {
    auto samples = static_cast<int>(seconds * sample_rate_);
    while (samples > 0) {
        const int count = std::min(samples, SPARE_SAMPLES);
        render(spare_left_.data(), spare_right_.data(), count);
        samples -= count;
    }
}

void AutoplayerCore::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* output, int output_channels, int samples,
                                                      const juce::AudioIODeviceCallbackContext&) {
    for (int channel = 0; channel < output_channels; ++channel) {
        if (output[channel] != nullptr) juce::FloatVectorOperations::clear(output[channel], samples);
    }
    for (int done = 0; done < samples; done += SPARE_SAMPLES) {
        const int count = std::min(samples - done, SPARE_SAMPLES);
        render(spare_left_.data(), spare_right_.data(), count);
        const bool is_mono = output_channels == 1;
        for (int channel = 0; channel < std::min(output_channels, 2); ++channel) {
            if (output[channel] == nullptr) continue;
            const float* source = channel == 0 ? spare_left_.data() : spare_right_.data();
            juce::FloatVectorOperations::addWithMultiply(output[channel] + done, source, is_mono ? 0.5f : 1.0f, count);
            if (is_mono) juce::FloatVectorOperations::addWithMultiply(output[channel] + done, spare_right_.data(), 0.5f, count);
        }
    }
}

void AutoplayerCore::audioDeviceAboutToStart(juce::AudioIODevice* device) { set_sample_rate(device->getCurrentSampleRate()); }

void AutoplayerCore::set_sample_rate(double sample_rate) {
    if (sample_rate == sample_rate_ || sample_rate <= 0.0) return;
    _execute_waiting();
    const std::vector<PresentGroup> groups =
        waiting_scene_ ? std::vector<PresentGroup>() : _present_groups(std::as_const(engine_).animals().animals());
    const whale_engine::Scene* scene = waiting_scene_ != nullptr ? waiting_scene_ : scene_;
    whale_engine::Scene present = scene != nullptr ? *scene : whale_engine::Scene{};
    if (waiting_scene_ == nullptr) present.groups.clear();
    waiting_scene_ = nullptr;
    present.controls = controls_;
    present.microphones = microphones_;
    sample_rate_ = sample_rate;
    engine_.prepare(sample_rate, library_);
    engine_.load(present);
    for (const PresentGroup& group : groups) engine_.animals().add_group(group.profile, group.count, group.distance, group.muted);
    _publish();
}

}  // namespace walsynth_autoplayer
