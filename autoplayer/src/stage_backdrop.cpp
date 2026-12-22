// Backdrop drawing; positions, speeds and opacities are those of mockup v5.
#include "stage_backdrop.hpp"

#include "look.hpp"
#include "stage_layout.hpp"

#include <whale_engine/waves.hpp>

#include <algorithm>
#include <cmath>

namespace walsynth_autoplayer {

namespace {

// Of the reference stage, whose surface lies at 150; the boat floats with the surface.
constexpr float REFERENCE_SKY = 150.0f;
constexpr float BOAT_X = 30.0f, BOAT_SCALE = 0.625f;
constexpr float BOAT_DRAUGHT = -74.0f;          // top of the boat picture against the surface
constexpr float KEEL = 143.0f * BOAT_SCALE;     // below it the boat picture holds only the cable
// The cable of boat.svg, drawn here so that it can come out of the front wave gradually. Its ends are
// CABLE_TOP and CABLE_END.
constexpr const char* CABLE = "M44 124 C38 154 50 184 45 214 C42 234 45 250 44 262";
constexpr float CABLE_TOP = 124.0f * BOAT_SCALE, CABLE_END = 262.0f * BOAT_SCALE;
constexpr float CABLE_WIDTH = 2.4f * BOAT_SCALE;
constexpr float CABLE_FADE = 49.0f;
const juce::Colour CABLE_COLOUR{0xffa9bcc9};
constexpr float HYDROPHONE_WIDTH = 60.0f * 0.62f, HYDROPHONE_HEIGHT = 110.0f * 0.62f;
constexpr float HYDROPHONE_OVERLAP = 8.0f;      // over the end of the cable
constexpr float HYDROPHONE_FLOOR = 8.0f;        // stays that much above the lower edge

float _boat_y(const Frame& frame) { return frame.surface_y() + BOAT_DRAUGHT; }

juce::Rectangle<float> _boat(const Frame& frame) { return {BOAT_X, _boat_y(frame), 240.0f * BOAT_SCALE, 270.0f * BOAT_SCALE}; }

juce::Rectangle<float> _air_label(const Frame& frame) { return {142.0f, _boat_y(frame) + 11.0f, 130.0f, 18.0f}; }

juce::Rectangle<float> _hydrophone_label(const Frame& frame) {
    const juce::Rectangle<float> area = StageBackdrop::hydrophone(frame);
    return {area.getRight() + 12.0f, area.getY() + 24.0f, 130.0f, 18.0f};
}

constexpr float OFF_OPACITY = 0.4f;
constexpr float CLICK_MARGIN = 6.0f;
const juce::Colour TOP_BAND(0xff1d6f8c);   // band-1 of water-bands.svg
constexpr float WAVE_ROOM = 10.0f;    // sky and water overlap that much around the surface, more than the back wave's height
// Rays at the middle of the ocean dial; from there on two more come up.
struct Ray {
    float x;   // left edge at that width, as a share of the picture's
    bool is_extra = false;
};
constexpr std::array<Ray, 6> RAYS = {{{0.076f}, {0.339f}, {0.593f}, {0.814f}, {0.215f, true}, {0.705f, true}}};
constexpr float RAY_WIDTH = 150.0f;
// The sun hangs where neither the boat nor the names of the lanes are.
constexpr float SUN_X = 0.72f, SUN_Y = 0.36f, SUN_SIZE = 130.0f;   // centre as shares of the sky
constexpr double SUNLESS_STORM = 0.5;
constexpr float BUBBLE_WAY = 430.0f;  // of the reference stage, for the speeds

// Storm, numbers of the mockup where it had them.
constexpr double STORM_GLIDE_S = 0.8;
constexpr double STORM_HASTE = 2.0;       // three times as fast at full storm
constexpr float CALM_WAVE = 0.85f;        // height against the picture
constexpr float STORM_WAVE = 1.25f;       // added to it, as a share
constexpr float STORM_RAYS = 0.625f;      // taken from the light
constexpr float STORM_SHADE = 0.4f;       // of the sky
constexpr float ROCKING = 0.055f, HEAVE = 6.0f;   // of the boat: radians and units
const juce::Colour STORM_COLOUR{0xff14202e};

struct Cloud {
    const char* art;
    float x, y, width, height, speed;
    bool is_storm = false;   // comes up with it
};
constexpr std::array<Cloud, 5> CLOUDS = {{
    {"cloud-1", 60.0f, 18.0f, 250.0f, 93.75f, 6.0f},
    {"cloud-2", 640.0f, 40.0f, 200.0f, 80.0f, 4.0f},
    {"cloud-2", 330.0f, 8.0f, 150.0f, 60.0f, 5.0f},
    {"cloud-1", 900.0f, 6.0f, 210.0f, 78.75f, 7.0f, true},
    {"cloud-1", 480.0f, 50.0f, 230.0f, 86.25f, 3.0f, true},
}};

float _wrapped(double value, float length) {
    return static_cast<float>(value - std::floor(value / static_cast<double>(length)) * static_cast<double>(length));
}

float _wave_scale(const BackdropState& state) {
    return CALM_WAVE * (1.0f + STORM_WAVE * static_cast<float>(state.storm));
}

void _paint_label(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& name, bool is_on) {
    const auto dot = juce::Rectangle<float>(8.0f, 8.0f).withCentre({area.getX() + 5.0f, area.getCentreY() + 1.0f});
    g.setColour(is_on ? colours::WARM : colours::GREY.withAlpha(0.55f));
    if (is_on) g.fillEllipse(dot);
    else g.drawEllipse(dot.reduced(0.5f), 1.2f);
    g.setFont(text_font(12.0f));
    g.drawText(name + (is_on ? " an" : " aus"), area.withTrimmedLeft(14.0f), juce::Justification::centredLeft, false);
}

}  // namespace

void BackdropState::advance(double seconds, double weather) {
    time_s += seconds;
    storm += (1.0 - std::exp(-seconds / STORM_GLIDE_S)) * (weather - storm);
    drift_s += seconds * (1.0 + STORM_HASTE * storm);
}

StageBackdrop::WaveRow StageBackdrop::_back_wave(const BackdropState& state) {
    return {360.0f, -_wrapped(state.drift_s * 8.0, 360.0f), 0.85f * _wave_scale(state), state.frame.surface_y() - 4.0f};
}

StageBackdrop::WaveRow StageBackdrop::_front_wave(const BackdropState& state) {
    return {300.0f, _wrapped(state.drift_s * 12.0, 300.0f) - 300.0f, _wave_scale(state), state.frame.surface_y() + 2.0f};
}

// The curve is that of waves.svg, two waves per tile.
juce::Path StageBackdrop::_along(const WaveRow& wave, float depth, float width, float bottom) {
    constexpr float CONTROL = 9.0f;
    const float half = wave.length / 4.0f, y = wave.line_y + depth * wave.scale;
    juce::Path area;
    area.startNewSubPath(wave.offset, y);
    float side = -1.0f;   // the first half goes up
    float x = wave.offset;
    for (; x < width; x += half, side = -side) area.quadraticTo(x + half / 2.0f, y + side * CONTROL * wave.scale, x + half, y);
    area.lineTo(x, bottom);
    area.lineTo(wave.offset, bottom);
    area.closeSubPath();
    return area;
}

// How far the water picture moves down so that its top band stays wide below the waves; a deep view
// squeezes the bands until that one vanishes behind them.
static float _top_band_shift(float water_height, float picture_height) {
    constexpr float BAND_END = 42.5f / 460.0f;   // highest point of band-2 in water-bands.svg
    constexpr float WIDTH = 90.0f;               // the waves cover about 40 of it, 55 in a storm
    constexpr float MOST = 0.4f;                 // of the water, when only little of it is in view
    return std::max(0.0f, std::min(WIDTH, MOST * water_height) - BAND_END * picture_height);
}

StageBackdrop::StageBackdrop(ArtLibrary& art) : art_(art) {
    juce::Random random(4);   // only spreads bubbles and gusts; any seed will do
    const auto between = [&random](float low, float high) { return low + random.nextFloat() * (high - low); };
    for (Bubble& bubble : bubbles_) bubble = {between(0.17f, 0.975f), between(18.0f, 43.0f), between(3.0f, 7.0f), between(0.0f, 600.0f)};
    for (Gust& gust : gusts_) gust = {between(0.08f, 0.88f), between(120.0f, 280.0f), between(30.0f, 90.0f), between(0.0f, 1400.0f)};
    for (Drop& drop : drops_) {
        drop = {between(0.0f, 1.0f), between(0.7f, 1.3f), between(14.0f, 44.0f), between(-50.0f, -10.0f), between(0.9f, 2.4f), between(0.0f, 1.0f)};
    }
}

void StageBackdrop::paint_sky(juce::Graphics& g, const BackdropState& state) {
    // Down behind the troughs of the back wave.
    const juce::Rectangle<float> sky(0.0f, 0.0f, state.frame.width, state.frame.surface_y() + WAVE_ROOM);
    art_.draw_still(g, "air-bands", sky, sky);
    g.setColour(STORM_COLOUR.withAlpha(STORM_SHADE * static_cast<float>(state.storm)));
    g.fillRect(sky);
    _paint_sun(g, state);
    _paint_clouds(g, state);
    g.setColour(state.mood.sky);
    g.fillRect(sky);
}

void StageBackdrop::_paint_sun(juce::Graphics& g, const BackdropState& state) {
    const auto shine = static_cast<float>(std::max(0.0, 1.0 - state.storm / SUNLESS_STORM));
    if (shine <= 0.0f) return;
    const juce::Point<float> centre(SUN_X * state.frame.width, SUN_Y * state.frame.surface_y());
    art_.draw(g, "sun", juce::Rectangle<float>(SUN_SIZE, SUN_SIZE).withCentre(centre), shine * (state.is_air_microphone_on ? 1.0f : 0.35f));
}

void StageBackdrop::_paint_rays(juce::Graphics& g, const BackdropState& state) {
    const juce::Graphics::ScopedSaveState inside(g);
    // They stand between the two waves and end behind the front one's line.
    constexpr float BEHIND = 6.0f;
    g.reduceClipRegion(_along(_front_wave(state), BEHIND, state.frame.width, state.frame.height));
    const auto ocean = static_cast<float>(state.ocean);
    const float surface = state.frame.surface_y() - 2.0f * WAVE_ROOM;   // above the highest crest
    // Narrow, short and faint for a quiet sea, broad and reaching the ground for a loud one.
    const float width = RAY_WIDTH * (0.3f + 1.4f * ocean);
    const float length = (state.frame.height - surface) * std::min(1.0f, 0.4f + 1.2f * ocean);
    const float light = std::min(1.0f, 2.0f * ocean) * (1.0f - STORM_RAYS * static_cast<float>(state.storm));
    for (const Ray& ray : RAYS) {
        const float share = ray.is_extra ? std::max(0.0f, 2.0f * ocean - 1.0f) : 1.0f;
        if (share * light <= 0.0f) continue;
        const float middle = ray.x * state.frame.width + RAY_WIDTH / 2.0f;
        art_.draw(g, "light-ray", {middle - width / 2.0f, surface, width, length}, share * light);
    }
}

void StageBackdrop::_paint_clouds(juce::Graphics& g, const BackdropState& state) {
    // Higher up in a taller sky.
    const float height = state.frame.surface_y() / REFERENCE_SKY;
    for (const Cloud& cloud : CLOUDS) {
        const float x = _wrapped(cloud.x + state.drift_s * cloud.speed, state.frame.width + cloud.width) - cloud.width;
        const float share = cloud.is_storm ? static_cast<float>(state.storm) : 1.0f;
        art_.draw(g, cloud.art, {x, cloud.y * height, cloud.width, cloud.height}, share * (state.is_air_microphone_on ? 0.95f : 0.35f));
    }
}

void StageBackdrop::paint_water(juce::Graphics& g, const BackdropState& state) {
    const Frame& frame = state.frame;
    const float surface = frame.surface_y();
    const WaveRow wave = _back_wave(state);
    {
        // The water ends at the back wave's line.
        const juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(_along(wave, 0.0f, frame.width, frame.height));
        // The picture holds the whole sea; a shallow view shows only its upper, lighter bands.
        const juce::Rectangle<float> water(0.0f, surface - WAVE_ROOM, frame.width, frame.height - surface + WAVE_ROOM);
        const float picture_height = water.getHeight() / frame.sea_share();
        const float shift = _top_band_shift(water.getHeight(), picture_height);
        g.setColour(TOP_BAND);
        g.fillRect(water.withHeight(shift + 1.0f));
        const juce::Rectangle<float> shifted = water.withTrimmedTop(shift);
        art_.draw_still(g, "water-bands", shifted.withHeight(picture_height), shifted);
        g.setColour(state.mood.water);
        g.fillRect(water);
    }
    _paint_waves(g, state, wave);
    _paint_rays(g, state);
    _paint_bubbles(g, state);
    _paint_wind(g, state);
}

void StageBackdrop::paint_front_wave(juce::Graphics& g, const BackdropState& state) {
    _paint_waves(g, state, _front_wave(state));
    _paint_spray(g, state);
}

void StageBackdrop::_paint_waves(juce::Graphics& g, const BackdropState& state, const WaveRow& wave) {
    constexpr float CREST = 26.0f, HEIGHT = 60.0f;   // of waves.svg
    // waves-storm.svg is the same line, 5/3 as high, with flecks of foam.
    constexpr float STORM_CREST = 38.0f, STORM_HEIGHT = 90.0f, STORM_SCALE = 0.6f;
    const auto foam = static_cast<float>(whale_engine::spray_share(state.storm));
    // Below its bands the picture goes on in the colour of the water down to a straight edge, which
    // would lie over the sea as a bar and cut off the light.
    constexpr float BANDS = 27.0f;   // below the line, in both pictures
    const juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(_along(wave, BANDS * std::lerp(1.0f, STORM_SCALE, foam), state.frame.width, 0.0f));
    for (float x = wave.offset; x < state.frame.width; x += wave.length) {
        // A little overlap hides the seam between two tiles.
        const juce::Rectangle<float> tile(x, wave.line_y - CREST * wave.scale, wave.length + 0.6f, HEIGHT * wave.scale);
        art_.draw(g, "waves", tile);
        if (foam > 0.0f) {
            const float storm_scale = STORM_SCALE * wave.scale;
            art_.draw(g, "waves-storm", {x, wave.line_y - STORM_CREST * storm_scale, wave.length + 0.6f, STORM_HEIGHT * storm_scale}, foam);
        }
        // Only the wave itself: boat and floes shine through its gaps.
        art_.draw_tint(g, "waves", tile, state.mood.water);
    }
}

void StageBackdrop::_paint_spray(juce::Graphics& g, const BackdropState& state) {
    const double share = whale_engine::spray_share(state.storm);
    const auto count = static_cast<std::size_t>(std::lround(share * static_cast<double>(drops_.size())));
    for (std::size_t index = 0; index < count; ++index) {
        const Drop& drop = drops_[index];
        // Every flight starts elsewhere; the golden ratio spreads the places evenly.
        const double flights = state.time_s / static_cast<double>(drop.period_s) + static_cast<double>(drop.phase);
        const auto way = static_cast<float>(flights - std::floor(flights));
        const float start = _wrapped(static_cast<double>(drop.x) + std::floor(flights) * 0.618034, 1.0f) * state.frame.width;
        const float x = start + way * drop.drift;
        const float y = state.frame.surface_y() - 4.0f * way * (1.0f - way) * drop.height;
        g.setColour(colours::WARM.withAlpha(0.85f * (1.0f - way * way)));
        g.fillEllipse(juce::Rectangle<float>(2.0f * drop.radius, 2.0f * drop.radius).withCentre({x, y}));
    }
}

void StageBackdrop::_paint_bubbles(juce::Graphics& g, const BackdropState& state) {
    const auto count = static_cast<std::size_t>(std::lround(state.bubbles * static_cast<double>(bubbles_.size())));
    for (std::size_t index = 0; index < count; ++index) {
        const Bubble& bubble = bubbles_[index];
        // Shares of the way up, so that a gliding surface does not make them jump.
        const float way = _wrapped(bubble.phase + state.time_s * bubble.speed, BUBBLE_WAY) / BUBBLE_WAY;
        const float y = state.frame.height - 10.0f - way * (state.frame.height - state.frame.surface_y() - 20.0f);
        const float x = bubble.x * state.frame.width + 4.0f * static_cast<float>(std::sin(state.time_s + static_cast<double>(index)));
        art_.draw(g, "bubble", juce::Rectangle<float>(2.0f * bubble.radius, 2.0f * bubble.radius).withCentre({x, y}),
                  state.is_hydrophone_on ? 1.0f : 0.35f);
    }
}

void StageBackdrop::_paint_wind(juce::Graphics& g, const BackdropState& state) {
    const auto count = static_cast<std::size_t>(std::lround(std::max(state.wind, state.storm) * static_cast<double>(gusts_.size())));
    g.setColour(colours::WARM.withAlpha(state.is_air_microphone_on ? 0.3f : 0.1f));
    for (std::size_t index = 0; index < count; ++index) {
        const Gust& gust = gusts_[index];
        const float x = state.frame.width + 120.0f - _wrapped(gust.phase + state.drift_s * gust.speed, state.frame.width + 320.0f);
        g.fillRoundedRectangle(x, gust.y * state.frame.surface_y(), gust.length, 1.5f, 0.75f);
    }
}

void StageBackdrop::paint_boat(juce::Graphics& g, const BackdropState& state) {
    const juce::Rectangle<float> boat = _boat(state.frame);
    {
        const juce::Graphics::ScopedSaveState rocking(g);
        const auto storm = static_cast<float>(state.storm);
        // Two periods without a common multiple, so that the boat does not swing like a pendulum.
        const auto roll = static_cast<float>(0.7 * std::sin(state.time_s * 1.7) + 0.3 * std::sin(state.time_s * 2.9));
        const auto heave = static_cast<float>(std::sin(state.time_s * 1.3));
        if (storm > 0.0f) {
            g.addTransform(juce::AffineTransform::rotation(storm * ROCKING * roll, boat.getCentreX(), state.frame.surface_y())
                               .translated(0.0f, storm * HEAVE * heave));
        }
        art_.draw(g, "air-mic", air_microphone(state.frame), state.is_air_microphone_on ? 1.0f : OFF_OPACITY);
        g.reduceClipRegion(boat.withHeight(KEEL).toNearestInt());
        art_.draw(g, "boat", boat);
    }
    if (state.has_labels) _paint_label(g, _air_label(state.frame), "Luft-Mikro", state.is_air_microphone_on);
}

void StageBackdrop::paint_hydrophone(juce::Graphics& g, const BackdropState& state) {
    const float opacity = state.is_hydrophone_on ? 1.0f : OFF_OPACITY;
    const juce::Rectangle<float> microphone = hydrophone(state.frame);
    // In shallow water the cable is shorter.
    const float top = _boat_y(state.frame) + CABLE_TOP, end = microphone.getY() + HYDROPHONE_OVERLAP;
    juce::Path cable = juce::Drawable::parseSVGPath(CABLE);
    cable.applyTransform(juce::AffineTransform::translation(0.0f, -CABLE_TOP / BOAT_SCALE)
                             .scaled(BOAT_SCALE, BOAT_SCALE * (end - top) / (CABLE_END - CABLE_TOP))
                             .translated(BOAT_X, top));
    const float hidden = _boat_y(state.frame) + KEEL - 4.0f;
    g.setGradientFill(juce::ColourGradient::vertical(CABLE_COLOUR.withAlpha(0.0f), hidden, CABLE_COLOUR.withAlpha(opacity), std::min(end, hidden + CABLE_FADE)));
    g.strokePath(cable, juce::PathStrokeType(CABLE_WIDTH));
    art_.draw(g, "hydrophone", microphone, opacity);
    if (state.has_labels) _paint_label(g, _hydrophone_label(state.frame), "Hydrophon", state.is_hydrophone_on);
}

juce::Rectangle<float> StageBackdrop::hydrophone(const Frame& frame) {
    const float y = std::min(_boat_y(frame) + CABLE_END - HYDROPHONE_OVERLAP, frame.height - HYDROPHONE_FLOOR - HYDROPHONE_HEIGHT);
    return {BOAT_X + 44.0f * BOAT_SCALE - HYDROPHONE_WIDTH / 2.0f, y, HYDROPHONE_WIDTH, HYDROPHONE_HEIGHT};
}

juce::Rectangle<float> StageBackdrop::air_microphone(const Frame& frame) {
    return {BOAT_X + 24.0f, _boat_y(frame) + 7.0f, 60.0f * 0.55f, 110.0f * 0.55f};
}

bool StageBackdrop::is_on_hydrophone(const Frame& frame, juce::Point<float> point) {
    return hydrophone(frame).expanded(CLICK_MARGIN).contains(point) || _hydrophone_label(frame).contains(point);
}

bool StageBackdrop::is_on_air_microphone(const Frame& frame, juce::Point<float> point) {
    return air_microphone(frame).expanded(CLICK_MARGIN, 0.0f).contains(point) || _air_label(frame).contains(point);
}

}  // namespace walsynth_autoplayer
