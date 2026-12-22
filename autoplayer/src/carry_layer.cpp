// Carry layer: one picture in the hand and those gliding home.
#include "carry_layer.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr double GLIDE_S = 0.55;
constexpr float CARRIED_OPACITY = 0.6f;
constexpr float NARROWEST = 0.12f;   // mid-turn it must not vanish

}  // namespace

CarryLayer::CarryLayer(ArtLibrary& art) : art_(art) { setInterceptsMouseClicks(false, false); }

void CarryLayer::carry(std::optional<CarriedPicture> picture) {
    if (!picture && !carried_) return;
    carried_ = std::move(picture);
    repaint();
}

void CarryLayer::glide_home(CarriedPicture picture, juce::Rectangle<float> home) {
    glides_.push_back({std::move(picture), home});
    repaint();
}

void CarryLayer::advance(double seconds) {
    if (glides_.empty()) return;
    for (Glide& glide : glides_) glide.time_s += seconds;
    std::erase_if(glides_, [](const Glide& glide) { return glide.time_s >= GLIDE_S; });
    repaint();
}

void CarryLayer::paint(juce::Graphics& g) {
    // Animals on the stage look to the left.
    if (carried_) art_.draw(g, carried_->art, carried_->area, CARRIED_OPACITY, ArtTone::full, -1.0f);
    for (const Glide& glide : glides_) {
        const auto time = static_cast<float>(glide.time_s / GLIDE_S);
        const float share = time * time * (3.0f - 2.0f * time);   // starts and ends gently
        const juce::Rectangle<float>& from = glide.picture.area;
        const auto size = juce::Rectangle<float>(std::lerp(from.getWidth(), glide.home.getWidth(), share),
                                                 std::lerp(from.getHeight(), glide.home.getHeight(), share));
        const float turn = 2.0f * share - 1.0f;
        art_.draw(g, glide.picture.art, size.withCentre(from.getCentre() + (glide.home.getCentre() - from.getCentre()) * share), 1.0f,
                  ArtTone::full, std::copysign(std::max(NARROWEST, std::abs(turn)), turn));
    }
}

}  // namespace walsynth_autoplayer
