// Scene engine: control blocks of animals, microphones and output safety, buffered for the host.
#include <whale_engine/scene_engine.hpp>

#include <whale_engine/scene_controls.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

constexpr double LEVEL_GLIDE_S = 0.1;
// The atmosphere is the same sea in every scene; the scene's seed moves the animals.
constexpr std::uint64_t ATMOSPHERE_SEED = 61;

}  // namespace

void SceneEngine::prepare(double sample_rate, std::span<const Profile* const> library) {
    library_ = library;
    animals_.prepare(sample_rate, library);
    mix_.prepare(sample_rate, ATMOSPHERE_SEED, CONTROL_BLOCK_SIZE);
    safety_.prepare(sample_rate);
    level_ = level_target_;
    level_share_ = 1.0 - std::exp(-1.0 / (LEVEL_GLIDE_S * sample_rate));
    read_ = CONTROL_BLOCK_SIZE;
}

void SceneEngine::load(const Scene& scene) {
    animals_.clear();
    animals_.set_seed(scene.seed);
    for (const SceneGroup& group : scene.groups) {
        const auto found = std::ranges::find_if(library_, [&](const Profile* profile) { return profile->id == group.profile; });
        if (found == library_.end()) continue;
        animals_.add_group(static_cast<std::size_t>(found - library_.begin()), group.count, group.distance, group.muted);
    }
    set_controls(scene.controls);
    set_microphones(scene.microphones);
    level_target_ = std::pow(10.0, scene.level_db / 20.0);
}

void SceneEngine::set_controls(const SceneControls& controls) {
    const SceneLevels levels = scene_levels(controls);
    animals_.set_controls(levels.whale_gain, levels.grammar);
    mix_.set_atmosphere(levels.ambience, levels.wind, levels.waves);
}

void SceneEngine::set_microphones(const MicrophoneMixSettings& settings) {
    mix_.set(settings);
    for (const Medium medium : {Medium::water, Medium::air}) {
        animals_.set_heard(medium, settings.microphones[static_cast<std::size_t>(medium)].is_on);
    }
}

void SceneEngine::_render_block() {
    mix_.begin(CONTROL_BLOCK_SIZE);
    animals_.render_tick(mix_);
    mix_.finish(left_.data(), right_.data(), CONTROL_BLOCK_SIZE);
    for (std::size_t index = 0; index < left_.size(); ++index) {
        level_ += level_share_ * (level_target_ - level_);
        left_[index] = static_cast<float>(left_[index] * level_);
        right_[index] = static_cast<float>(right_[index] * level_);
        safety_.process(left_[index], right_[index]);
    }
}

void SceneEngine::render(float* left, float* right, int samples) {
    for (int done = 0; done < samples;) {
        if (read_ == CONTROL_BLOCK_SIZE) {
            _render_block();
            read_ = 0;
        }
        const int count = std::min(samples - done, CONTROL_BLOCK_SIZE - read_);
        std::copy_n(left_.begin() + read_, count, left + done);
        std::copy_n(right_.begin() + read_, count, right + done);
        read_ += count;
        done += count;
    }
}

void SceneEngine::move_silently(int samples) {
    silent_samples_ += samples;
    for (; silent_samples_ >= CONTROL_BLOCK_SIZE; silent_samples_ -= CONTROL_BLOCK_SIZE) animals_.move_tick();
}

}  // namespace whale_engine
