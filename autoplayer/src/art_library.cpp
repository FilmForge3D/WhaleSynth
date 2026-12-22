// Art library: SVG lookup in the binary data, size steps, mirrored drawing.
#include "art_library.hpp"

#include <autoplayer_art.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace walsynth_autoplayer {

namespace {

// Widths double from step to step, so an image is never drawn at less than half its size, where
// bilinear scaling would start to skip pixels.
constexpr int SMALLEST_WIDTH = 32;
constexpr int LARGEST_WIDTH = 4096;

std::unique_ptr<juce::XmlElement> _embedded_svg(std::string_view name) {
    const juce::String file = juce::String(std::string(name)) + ".svg";
    for (int index = 0; index < autoplayer_art::namedResourceListSize; ++index) {
        if (file != autoplayer_art::originalFilenames[index]) continue;
        int size = 0;
        const char* data = autoplayer_art::getNamedResource(autoplayer_art::namedResourceList[index], size);
        return juce::parseXML(juce::String::fromUTF8(data, size));
    }
    return nullptr;
}

}  // namespace

ArtLibrary::Art& ArtLibrary::_art(std::string_view name) {
    const auto found = arts_.find(name);
    if (found != arts_.end()) return found->second;
    Art& art = arts_[std::string(name)];
    const auto svg = _embedded_svg(name);
    jassert(svg != nullptr);
    if (svg == nullptr) return art;
    const auto view_box = juce::StringArray::fromTokens(svg->getStringAttribute("viewBox"), " ", "");
    if (view_box.size() == 4) {
        art.width = view_box[2].getFloatValue();
        art.height = view_box[3].getFloatValue();
    }
    art.whole.drawable = juce::Drawable::createFromSVG(*svg);
    art.parts = _parts(*svg);
    return art;
}

ArtLibrary::Motion ArtLibrary::_motion_of(const juce::String& group) {
    if (group.startsWith("tail")) return Motion::tail;
    if (group == "jaw") return Motion::jaw;
    if (group == "hem-near") return Motion::hem_near;
    if (group == "hem-far") return Motion::hem_far;
    if (!group.startsWith("flipper")) return Motion::none;
    return group.endsWith("far") ? Motion::flipper_far : Motion::flipper_near;
}

std::vector<ArtLibrary::Layer> ArtLibrary::_parts(const juce::XmlElement& svg) {
    // One SVG per moving group and one per run of unmoving groups, each with all definitions.
    std::vector<std::pair<juce::XmlElement, Layer>> parts;
    for (const juce::XmlElement* child : svg.getChildIterator()) {
        if (!child->hasTagName("g")) continue;
        const Motion motion = _motion_of(child->getStringAttribute("id"));
        if (parts.empty() || motion != Motion::none || parts.back().second.motion != Motion::none) {
            juce::XmlElement part(svg.getTagName());
            for (int index = 0; index < svg.getNumAttributes(); ++index) part.setAttribute(svg.getAttributeName(index), svg.getAttributeValue(index));
            if (const juce::XmlElement* definitions = svg.getChildByName("defs")) part.addChildElement(new juce::XmlElement(*definitions));
            const auto pivot = juce::StringArray::fromTokens(child->getStringAttribute("data-pivot"), " ", "");
            Layer layer;
            layer.motion = motion;
            if (pivot.size() == 2) layer.pivot = {pivot[0].getFloatValue(), pivot[1].getFloatValue()};
            parts.emplace_back(std::move(part), std::move(layer));
        }
        parts.back().first.addChildElement(new juce::XmlElement(*child));
    }
    std::vector<Layer> layers;
    for (auto& [part, layer] : parts) {
        layer.drawable = juce::Drawable::createFromSVG(part);
        layers.push_back(std::move(layer));
    }
    return layers;
}

juce::AffineTransform ArtLibrary::_movement(const Layer& layer, const Pose& pose) {
    // Small enough that the joints under the body never show.
    constexpr float TAIL_DEGREES = 6.0f, FLIPPER_DEGREES = 6.0f, JAW_DEGREES = 2.0f, HEM_STRETCH = 0.14f;
    const auto beat = [&](float delay) { return pose.strength * std::sin(juce::MathConstants<float>::twoPi * (pose.swim - delay)); };
    const auto turned = [&](float degrees) { return juce::AffineTransform::rotation(juce::degreesToRadians(degrees), layer.pivot.x, layer.pivot.y); };
    const auto stretched = [&](float factor) { return juce::AffineTransform::scale(1.0f, factor, layer.pivot.x, layer.pivot.y); };
    switch (layer.motion) {
        case Motion::tail: return turned(TAIL_DEGREES * beat(0.0f));
        case Motion::flipper_near: return turned(FLIPPER_DEGREES * beat(0.25f));
        case Motion::flipper_far: return turned(FLIPPER_DEGREES * beat(0.4f));
        case Motion::jaw: return turned(JAW_DEGREES * pose.mouth);
        case Motion::hem_near: return stretched(1.0f + HEM_STRETCH * beat(0.0f));
        case Motion::hem_far: return stretched(1.0f + HEM_STRETCH * beat(0.35f));
        case Motion::none: break;
    }
    return {};
}

const juce::Image& ArtLibrary::_image(const Art& art, Layer& layer, int pixel_width, ArtTone tone) {
    const int key = tone == ArtTone::grey ? -pixel_width : pixel_width;
    const auto found = layer.images.find(key);
    if (found != layer.images.end()) return found->second;
    const float scale = static_cast<float>(pixel_width) / art.width;
    const int pixel_height = std::max(1, static_cast<int>(std::lround(art.height * scale)));
    juce::Image image(juce::Image::ARGB, pixel_width, pixel_height, true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        if (layer.drawable != nullptr) layer.drawable->draw(g, 1.0f, juce::AffineTransform::scale(scale));
    }
    if (tone == ArtTone::grey) image.desaturate();
    return layer.images[key] = juce::NativeImageType().convert(image);
}

void ArtLibrary::_draw_layer(juce::Graphics& g, const Art& art, Layer& layer, juce::Rectangle<float> area, ArtTone tone, float facing,
                             const juce::AffineTransform& movement, bool is_mask) {
    const float pixels = area.getWidth() * g.getInternalContext().getPhysicalPixelScaleFactor();
    int step = SMALLEST_WIDTH;
    while (static_cast<float>(step) < pixels && step < LARGEST_WIDTH) step *= 2;
    const juce::Image& image = _image(art, layer, step, tone);
    g.drawImageTransformed(image, juce::AffineTransform::scale(art.width / static_cast<float>(image.getWidth()), art.height / static_cast<float>(image.getHeight()))
                                      .followedBy(movement)
                                      .translated(-art.width / 2.0f, -art.height / 2.0f)
                                      .scaled(facing * area.getWidth() / art.width, area.getHeight() / art.height)
                                      .translated(area.getCentreX(), area.getCentreY()),
                           is_mask);
}

void ArtLibrary::draw_tint(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, juce::Colour tint) {
    if (tint.isTransparent() || area.isEmpty()) return;
    Art& art = _art(name);
    const juce::Graphics::ScopedSaveState state(g);
    g.setColour(tint);
    _draw_layer(g, art, art.whole, area, ArtTone::full, 1.0f, {}, true);
}

void ArtLibrary::draw(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, float opacity, ArtTone tone, float facing) {
    if (opacity <= 0.0f || area.isEmpty()) return;
    Art& art = _art(name);
    const juce::Graphics::ScopedSaveState state(g);
    g.setOpacity(opacity);
    _draw_layer(g, art, art.whole, area, tone, facing, {});
}

void ArtLibrary::draw_animal(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, float opacity, ArtTone tone, float facing,
                             const Pose& pose) {
    if (opacity <= 0.0f || area.isEmpty()) return;
    Art& art = _art(name);
    const juce::Graphics::ScopedSaveState state(g);
    g.setOpacity(1.0f);
    // Faded as one picture: otherwise the joints would shine through the body.
    const bool is_faded = opacity < 1.0f;
    if (is_faded) g.beginTransparencyLayer(opacity);
    for (Layer& layer : art.parts) _draw_layer(g, art, layer, area, tone, facing, _movement(layer, pose));
    if (is_faded) g.endTransparencyLayer();
}

float ArtLibrary::shape_of(std::string_view name) {
    const Art& art = _art(name);
    return art.height / art.width;
}

void ArtLibrary::draw_still(juce::Graphics& g, std::string_view name, juce::Rectangle<float> area, juce::Rectangle<float> visible, float opacity) {
    visible = visible.getIntersection(area);
    if (opacity <= 0.0f || visible.isEmpty()) return;
    Art& art = _art(name);
    const StillPlace place{area, visible, g.getInternalContext().getPhysicalPixelScaleFactor()};
    const bool is_moving = art.still.isValid() && place != art.last_place;
    art.last_place = place;
    if (is_moving) return draw(g, name, area, opacity);
    if (place != art.still_place) {
        const int width = std::max(1, juce::roundToInt(visible.getWidth() * place.pixels_per_unit));
        const int height = std::max(1, juce::roundToInt(visible.getHeight() * place.pixels_per_unit));
        juce::Image image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        {
            juce::Graphics picture(image);
            const auto transform = juce::AffineTransform::scale(area.getWidth() / art.width, area.getHeight() / art.height)
                                       .translated(area.getPosition() - visible.getPosition())
                                       .scaled(static_cast<float>(width) / visible.getWidth(), static_cast<float>(height) / visible.getHeight());
            if (art.whole.drawable != nullptr) art.whole.drawable->draw(picture, 1.0f, transform);
        }
        art.still = juce::NativeImageType().convert(image);
        art.still_place = place;
    }
    const juce::Graphics::ScopedSaveState state(g);
    g.setOpacity(opacity);
    g.drawImageTransformed(art.still, juce::AffineTransform::scale(visible.getWidth() / static_cast<float>(art.still.getWidth()),
                                                                   visible.getHeight() / static_cast<float>(art.still.getHeight()))
                                          .translated(visible.getPosition()));
}

}  // namespace walsynth_autoplayer
