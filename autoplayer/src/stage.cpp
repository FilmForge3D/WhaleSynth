// Stage: sprites following the engine's animals, drawing in layers, dragging.
#include "stage.hpp"

#include "look.hpp"
#include "species_table.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace walsynth_autoplayer {

namespace {

constexpr double FOLLOW_PER_S = 3.7;       // how fast a sprite closes the gap to its place
constexpr float BOB_HEIGHT = 4.0f;
constexpr float DRAG_THRESHOLD = 4.0f;
// Rarely one animal of a group looks away from the boat for some seconds.
constexpr double TURN_CHECK_S = 3.0;
constexpr float TURN_CHANCE = 0.05f;
constexpr double TURN_SHORTEST_S = 6.0, TURN_SPREAD_S = 8.0;
constexpr float TURN_PER_S = 3.0f;
constexpr float NARROWEST = 0.12f;         // mid-turn an animal must not vanish
constexpr double RING_S = 1.4;
// Tail beats per second of an animal of the humpback's size at rest (smaller ones beat faster), and
// more per unit it swims.
constexpr double BEATS_PER_S = 0.2, BEATS_PER_UNIT = 0.004;
constexpr float RESTING_STROKE = 0.25f;   // of a seal on the ice
constexpr double MOUTH_S = 0.4;
// Colour mood, chosen by eye from stills (design/autoplayer/farbstimmung-auswahl.png): a tint between
// its variants A (0.2) and B (0.38) and a hint of the glow of C (0.5).
constexpr float TINT = 0.28f, GLOW = 0.22f;
constexpr float GLOW_LENGTHS = 1.7f;      // radius in body lengths
constexpr float NEARNESS = 0.6f;          // the farthest animal counts that much less
constexpr float OTHER_MEDIUM = 0.5f;      // animals of the air for the water and the other way round
constexpr double MOOD_S = 1.2;            // time constant of the change
// Reclining surface of the floe picture, and the seal's belly below the middle of its picture.
constexpr float FLOE_TOP = 31.0f / 96.0f, SEAL_BELLY = 40.0f / 200.0f;
constexpr float SMALLEST_CLICK_WIDTH = 34.0f, SMALLEST_CLICK_HEIGHT = 22.0f;

constexpr float PICTURE_WIDTH = 400.0f;    // of every animal's viewBox
// Down to here below the surface a seal lies on the ice.
constexpr float ICE_DEPTH = 12.0f;
// In the bare picture there may be nothing outside the window, so its edge counts as outside.
constexpr float EDGE_STRIP = 32.0f;

}  // namespace

Stage::Stage(AutoplayerCore& core, ArtLibrary& art) : core_(core), art_(art), backdrop_(art) { setOpaque(true); }

const std::string& Stage::_profile_id(const whale_engine::AnimalState& animal) const { return core_.profiles()[animal.profile].id; }

Stage::Sprite* Stage::_sprite(std::uint32_t id) {
    const auto found = std::ranges::find(sprites_, id, &Sprite::id);
    return found == sprites_.end() ? nullptr : &*found;
}

const Stage::Sprite* Stage::_sprite(std::uint32_t id) const {
    const auto found = std::ranges::find(sprites_, id, &Sprite::id);
    return found == sprites_.end() ? nullptr : &*found;
}

const whale_engine::AnimalState* Stage::_animal(std::uint32_t id) const {
    const auto found = std::ranges::find(animals_, id, &whale_engine::AnimalState::id);
    return found == animals_.end() ? nullptr : &*found;
}

std::size_t Stage::animal_count() const {
    return static_cast<std::size_t>(std::ranges::count_if(animals_, [](const auto& animal) { return !animal.is_leaving; }));
}

std::optional<juce::Point<float>> Stage::position_of(std::uint32_t id) const {
    const Sprite* sprite = _sprite(id);
    return sprite == nullptr ? std::nullopt : std::optional(sprite->position);
}

bool Stage::_is_heard(const whale_engine::AnimalState& animal) const {
    const bool is_in_water = look_of(_profile_id(animal)).habitat == Habitat::water;
    return core_.is_microphone_on(is_in_water ? whale_engine::Medium::water : whale_engine::Medium::air);
}

juce::Point<float> Stage::_target(const whale_engine::AnimalState& animal) const {
    const std::string& profile = _profile_id(animal);
    const float length = length_at(profile, animal.distance);
    // A seal moves only with its floe, which _paint_floes() keeps under it.
    const bool is_on_floe = look_of(profile).habitat == Habitat::surface;
    const float bob = is_on_floe ? 0.0f : BOB_HEIGHT * static_cast<float>(animal.lift);
    return {frame_.x_at(animal.distance), lanes_.y_of(profile) + place_offset(profile, animal.place) * length - bob};
}

std::size_t Stage::_form_at(std::size_t profile, float y) const {
    if (!is_seal(core_.profiles()[profile].id)) return profile;
    const auto found = std::ranges::find(core_.profiles(), y < frame_.surface_y() + ICE_DEPTH ? SEAL_ON_ICE : SEAL_IN_WATER, &whale_engine::Profile::id);
    return static_cast<std::size_t>(found - core_.profiles().begin());
}

std::size_t Stage::_shown_profile(const whale_engine::AnimalState& animal) const {
    return _is_dragged(animal.id) ? _form_at(animal.profile, drag_->position.y) : animal.profile;
}

juce::Rectangle<float> Stage::_picture(const std::string& profile, juce::Point<float> middle) {
    const SpeciesLook& look = look_of(profile);
    const float width = length_at(profile, frame_.distance_at(middle.x)) * ART_WIDTH;
    return {middle.x - width / 2.0f, middle.y - look.body_y / PICTURE_WIDTH * width, width, width * art_.shape_of(look.art)};
}

juce::Rectangle<float> Stage::_click_area(const whale_engine::AnimalState& animal, const Sprite& sprite) const {
    // Without the empty corners of the picture, but never too small to hit.
    const float width = length_at(_profile_id(animal), frame_.distance_at(sprite.position.x)) * ART_WIDTH;
    return juce::Rectangle<float>(std::max(SMALLEST_CLICK_WIDTH, width * 0.92f), std::max(SMALLEST_CLICK_HEIGHT, width * 0.3f))
        .withCentre(sprite.position);
}

void Stage::advance(double seconds) {
    backdrop_state_.advance(seconds, core_.controls().weather);
    backdrop_state_.bubbles = core_.controls().bubbles;
    backdrop_state_.wind = core_.controls().wind;
    backdrop_state_.ocean = core_.controls().ocean;
    backdrop_state_.is_hydrophone_on = core_.is_microphone_on(whale_engine::Medium::water);
    backdrop_state_.is_air_microphone_on = core_.is_microphone_on(whale_engine::Medium::air);
    animals_ = core_.animals();
    std::ranges::sort(animals_, {}, [](const whale_engine::AnimalState& animal) { return std::tuple(animal.group, animal.layer, animal.id); });
    _update_lanes();
    const float surface = frame_.surface_y();
    frame_.follow(view_for(lanes_.species(), core_.profiles()), seconds);
    backdrop_state_.frame = frame_;
    _update_lanes();
    _update_sprites(seconds, frame_.surface_y() - surface);
    _turn_someone(seconds);
    _update_mood(seconds);
    repaint();
}

void Stage::_update_lanes() {
    std::string extra;
    if (hover_) extra = core_.profiles()[hover_->profile].id;
    if (drag_ && drag_->is_moving && _animal(drag_->id) != nullptr) extra = core_.profiles()[_shown_profile(*_animal(drag_->id))].id;
    lanes_ = Lanes(frame_, species_on_stage(animals_, core_.profiles(), extra), core_.profiles());
}

void Stage::_add_sprite(const whale_engine::AnimalState& animal) {
    Sprite sprite;
    sprite.id = animal.id;
    sprite.position = _target(animal);
    sprite.ring_phase = random_.nextDouble();
    sprite.pose.swim = random_.nextFloat();
    sprite.pose.strength = look_of(_profile_id(animal)).habitat == Habitat::surface ? RESTING_STROKE : 1.0f;
    const auto drop = std::ranges::find(drops_, animal.profile, &Drop::profile);
    if (drop != drops_.end()) {
        // It appears where it was let go and swims to its lane.
        sprite.position.y = drop->y;
        drops_.erase(drop);
    }
    sprites_.push_back(sprite);
}

void Stage::_update_sprites(double seconds, float surface_moved) {
    std::erase_if(sprites_, [this](const Sprite& sprite) { return _animal(sprite.id) == nullptr; });
    if (drag_ && _animal(drag_->id) == nullptr) drag_.reset();
    const auto share = static_cast<float>(1.0 - std::exp(-FOLLOW_PER_S * seconds));
    for (const whale_engine::AnimalState& animal : animals_) {
        if (_sprite(animal.id) == nullptr) _add_sprite(animal);
        Sprite& sprite = *_sprite(animal.id);
        // Ice floats with the surface instead of swimming after it.
        if (look_of(_profile_id(animal)).habitat == Habitat::surface) sprite.position.y += surface_moved;
        const juce::Point<float> before = sprite.position;
        if (_is_dragged(animal.id)) {
            sprite.position = drag_->position;
        } else if (!animal.is_leaving) {
            sprite.position += (_target(animal) - sprite.position) * share;
        }
        sprite.turned_s = std::max(0.0, sprite.turned_s - seconds);
        const float step = TURN_PER_S * static_cast<float>(seconds);
        sprite.facing = std::clamp(sprite.facing + (sprite.turned_s > 0.0 ? step : -step), -1.0f, 1.0f);
        sprite.ring_phase = std::fmod(sprite.ring_phase + seconds / RING_S, 1.0);
        _move_fins(sprite, animal, sprite.position.getDistanceFrom(before), seconds);
    }
}

bool Stage::_is_singing(const whale_engine::AnimalState& animal) const {
    return animal.is_sounding && !animal.is_muted && !animal.is_leaving && !core_.is_paused() && _is_heard(animal);
}

void Stage::_move_fins(Sprite& sprite, const whale_engine::AnimalState& animal, float moved, double seconds) {
    const double beats = seconds * BEATS_PER_S / look_of(_profile_id(animal)).size + BEATS_PER_UNIT * static_cast<double>(moved);
    sprite.pose.swim = std::fmod(sprite.pose.swim + static_cast<float>(beats), 1.0f);
    const auto step = static_cast<float>(seconds / MOUTH_S);
    sprite.pose.mouth = std::clamp(sprite.pose.mouth + (_is_singing(animal) ? step : -step), 0.0f, 1.0f);
}

void Stage::_turn_someone(double seconds) {
    turn_wait_s_ -= seconds;
    if (turn_wait_s_ > 0.0) return;
    turn_wait_s_ = TURN_CHECK_S;
    // animals_ is sorted by group, so a group is one run.
    for (auto first = animals_.begin(); first != animals_.end();) {
        const auto last = std::find_if(first, animals_.end(), [&](const auto& animal) { return animal.group != first->group; });
        const bool is_someone_turned = std::any_of(first, last, [this](const auto& animal) { return _sprite(animal.id)->turned_s > 0.0; });
        if (last - first >= 2 && !is_someone_turned && random_.nextFloat() < TURN_CHANCE) {
            const auto chosen = first + random_.nextInt(static_cast<int>(last - first));
            _sprite(chosen->id)->turned_s = TURN_SHORTEST_S + random_.nextDouble() * TURN_SPREAD_S;
        }
        first = last;
    }
}

float Stage::_opacity(const whale_engine::AnimalState& animal) const {
    // Outside the stage the carry layer shows it.
    if (_sprite(animal.id)->is_gone || (_is_dragged(animal.id) && drag_->is_outside)) return 0.0f;
    float opacity = static_cast<float>(animal.presence);
    if (animal.is_muted) opacity *= 0.5f;
    if (!_is_heard(animal)) opacity *= 0.18f;
    return opacity;
}

void Stage::paint(juce::Graphics& g) {
    static constexpr std::array<Layer, 11> LAYERS = {
        &Stage::_paint_sky,        &Stage::_paint_water,   &Stage::_paint_glow,   &Stage::_paint_lanes,   &Stage::_paint_boat,  &Stage::_paint_floes,
        &Stage::_paint_front_wave, &Stage::_paint_hydrophone, &Stage::_paint_animals, &Stage::_paint_hover,
        &Stage::_paint_edge,
    };
    for (const Layer layer : LAYERS) (this->*layer)(g);
}

void Stage::resized() {
    frame_.width = static_cast<float>(getWidth());
    frame_.height = static_cast<float>(getHeight());
    backdrop_state_.frame = frame_;
    _update_lanes();
}

void Stage::set_bare(bool is_bare) {
    is_bare_ = is_bare;
    backdrop_state_.has_labels = !is_bare;
}

bool Stage::is_inside(juce::Point<float> point) const {
    return getLocalBounds().toFloat().reduced(is_bare_ ? EDGE_STRIP : 0.0f).contains(point);
}

void Stage::_paint_edge(juce::Graphics& g) {
    if (!is_bare_ || !drag_ || !drag_->is_moving) return;
    g.setColour(colours::WARM.withAlpha(drag_->is_outside ? 0.35f : 0.12f));
    g.drawRect(getLocalBounds().toFloat(), EDGE_STRIP);
}

juce::Colour Stage::_mood_of(whale_engine::Medium medium) const {
    float red = 0.0f, green = 0.0f, blue = 0.0f, coloured = 0.0f, all = 0.0f;
    for (const whale_engine::AnimalState& animal : animals_) {
        if (animal.is_leaving) continue;
        const SpeciesLook& look = look_of(_profile_id(animal));
        const bool is_at_home = (look.habitat == Habitat::water) == (medium == whale_engine::Medium::water);
        const float weight = (1.0f - NEARNESS * static_cast<float>(animal.distance)) * (is_at_home ? 1.0f : OTHER_MEDIUM);
        all += weight;
        if (look.mood == 0) continue;
        const juce::Colour colour(look.mood);
        red += weight * colour.getFloatRed();
        green += weight * colour.getFloatGreen();
        blue += weight * colour.getFloatBlue();
        coloured += weight;
    }
    if (coloured <= 0.0f) return {};
    // Real species thin the tint, but only once they are in the majority.
    return juce::Colour::fromFloatRGBA(red / coloured, green / coloured, blue / coloured, TINT * std::min(1.0f, 1.5f * coloured / all));
}

void Stage::_update_mood(double seconds) {
    const auto share = static_cast<float>(1.0 - std::exp(-seconds / MOOD_S));
    const auto glide = [share](juce::Colour& now, juce::Colour aim, float& strength) {
        // Fading in or out only the strength changes, not the colour.
        if (now.getAlpha() == 0) now = aim.withAlpha(0.0f);
        if (aim.isTransparent()) aim = now.withAlpha(0.0f);
        strength += share * (aim.getFloatAlpha() - strength);
        now = now.withAlpha(1.0f).interpolatedWith(aim.withAlpha(1.0f), share).withAlpha(strength);
    };
    glide(backdrop_state_.mood.sky, _mood_of(whale_engine::Medium::air), sky_strength_);
    glide(backdrop_state_.mood.water, _mood_of(whale_engine::Medium::water), water_strength_);
}

void Stage::_paint_glow(juce::Graphics& g) {
    const juce::Rectangle<float> stage = getLocalBounds().toFloat();
    for (const whale_engine::AnimalState& animal : animals_) {
        const SpeciesLook& look = look_of(_profile_id(animal));
        const float strength = GLOW * _opacity(animal);
        if (look.mood == 0 || strength <= 0.0f) continue;
        const juce::Point<float> middle = _sprite(animal.id)->position;
        const float radius = GLOW_LENGTHS * length_at(_profile_id(animal), animal.distance);
        const juce::Colour colour(look.mood);
        juce::ColourGradient light(colour.withAlpha(strength), middle, colour.withAlpha(0.0f), middle.translated(radius, 0.0f), true);
        light.addColour(0.35, colour.withAlpha(strength * 0.7f));   // without a visible rim
        light.addColour(0.7, colour.withAlpha(strength * 0.18f));
        g.setGradientFill(light);
        // It ends at the surface, behind the front wave.
        const bool is_in_water = look.habitat == Habitat::water;
        const auto medium = is_in_water ? stage.withTop(frame_.surface_y()) : stage.withBottom(frame_.surface_y());
        g.fillRect(juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(middle).getIntersection(medium));
    }
}

void Stage::_paint_lanes(juce::Graphics& g) {
    if (is_bare_) return;
    const whale_engine::AnimalState* dragged = drag_ && drag_->is_moving ? _animal(drag_->id) : nullptr;
    constexpr std::array<float, 2> DASHES = {2.0f, 6.0f};
    for (const std::string& profile : lanes_.species()) {
        const bool is_aim = (dragged != nullptr && core_.profiles()[_shown_profile(*dragged)].id == profile) || (hover_ && core_.profiles()[hover_->profile].id == profile);
        const float y = lanes_.y_of(profile);
        g.setColour(colours::WARM.withAlpha(is_aim ? 0.6f : 0.12f));
        g.drawDashedLine({240.0f, y, frame_.width, y}, DASHES.data(), static_cast<int>(DASHES.size()), 1.5f);
        g.setColour(is_aim ? colours::WARM : colours::GREY.withAlpha(0.6f));
        g.setFont(text_font(11.0f));
        const auto found = std::ranges::find(core_.profiles(), profile, &whale_engine::Profile::id);
        g.drawText(juce::String::fromUTF8(display_name(*found).c_str()), juce::Rectangle<float>(frame_.width - 208.0f, y - 18.0f, 200.0f, 16.0f),
                   juce::Justification::centredRight, false);
    }
}

std::vector<Stage::Floe> Stage::_floes() const {
    std::vector<Floe> floes;
    for (auto first = animals_.begin(); first != animals_.end();) {
        const auto last = std::find_if(first, animals_.end(), [&](const auto& animal) { return animal.group != first->group; });
        const std::string& profile = _profile_id(*first);
        float left = frame_.width, right = 0.0f, y = 0.0f, opacity = 0.0f;
        for (auto animal = first; animal != last && look_of(profile).habitat == Habitat::surface; ++animal) {
            const Sprite& sprite = *_sprite(animal->id);
            if (_is_dragged(animal->id) || sprite.is_gone) continue;
            left = std::min(left, sprite.position.x);
            right = std::max(right, sprite.position.x);
            y = std::max(y, sprite.position.y);
            // Muting a seal does not touch its floe.
            opacity = std::max(opacity, static_cast<float>(animal->presence) * (_is_heard(*animal) ? 1.0f : 0.5f));
        }
        if (opacity > 0.0f) {
            const float length = length_at(profile, frame_.distance_at((left + right) / 2.0f));
            const float height = length * 0.6f;
            const float belly = y + length * ART_WIDTH * SEAL_BELLY / 2.0f;
            floes.push_back({{left - length * 0.75f, belly - height * FLOE_TOP, right - left + length * 1.5f, height}, opacity});
        }
        first = last;
    }
    return floes;
}

std::vector<juce::Rectangle<float>> Stage::floes() const {
    std::vector<juce::Rectangle<float>> areas;
    for (const Floe& floe : _floes()) areas.push_back(floe.area);
    return areas;
}

void Stage::_paint_floes(juce::Graphics& g) {
    for (const Floe& floe : _floes()) art_.draw(g, "ice-floe", floe.area, floe.opacity);
}

void Stage::_paint_ring(juce::Graphics& g, const Sprite& sprite, juce::Rectangle<float> area) const {
    const auto phase = static_cast<float>(sprite.ring_phase);
    const float radius = 6.0f + phase * area.getWidth() * 0.35f;
    const juce::Point<float> head(area.getCentreX() + area.getWidth() * 0.4f * sprite.facing, sprite.position.y);
    g.setColour(colours::WARM.withAlpha((1.0f - phase) * (0.3f + 0.7f * static_cast<float>(core_.controls().whales))));
    g.drawEllipse(juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(head), 1.5f);
}

void Stage::_paint_animals(juce::Graphics& g) {
    for (const whale_engine::AnimalState& animal : animals_) {
        const Sprite& sprite = *_sprite(animal.id);
        const std::string& profile = core_.profiles()[_shown_profile(animal)].id;
        const juce::Rectangle<float> area = _picture(profile, sprite.position);
        if (_is_singing(animal)) _paint_ring(g, sprite, area);
        const float facing = std::copysign(std::max(NARROWEST, std::abs(sprite.facing)), sprite.facing);
        art_.draw_animal(g, look_of(profile).art, area, _opacity(animal), animal.is_muted ? ArtTone::grey : ArtTone::full, facing, sprite.pose);
    }
}

void Stage::_paint_hover(juce::Graphics& g) {
    if (!hover_) return;
    const std::string& profile = core_.profiles()[hover_->profile].id;
    art_.draw(g, look_of(profile).art, _picture(profile, hover_->point), 0.6f, ArtTone::full, -1.0f);
}

CarriedPicture Stage::picture_at(std::size_t profile, juce::Point<float> point) {
    const std::string& id = core_.profiles()[_form_at(profile, point.y)].id;
    return {std::string(look_of(id).art), _picture(id, point)};
}

void Stage::hover(std::size_t profile, juce::Point<float> point) {
    hover_.reset();
    if (is_inside(point)) hover_ = Hover{_form_at(profile, point.y), {frame_.x_at(frame_.distance_at(point.x)), point.y}};
    _update_lanes();
    repaint();
}

bool Stage::drop(std::size_t profile, juce::Point<float> point) {
    hover_.reset();
    profile = _form_at(profile, point.y);
    const bool is_staying = is_inside(point) && !is_full();
    if (is_staying) {
        drops_.push_back({profile, point.y});
        core_.add(profile, frame_.distance_at(point.x));
        _notify_edit();
    }
    _update_lanes();
    repaint();
    return is_staying;
}

Stage::Recalled Stage::recall(std::size_t profile) {
    Recalled recalled;
    for (const whale_engine::AnimalState& animal : animals_) {
        const bool is_meant = animal.profile == profile || (is_seal(_profile_id(animal)) && is_seal(core_.profiles()[profile].id));
        Sprite* sprite = _sprite(animal.id);
        if (!is_meant || animal.is_leaving || sprite == nullptr) continue;
        recalled.animals.push_back(animal);
        recalled.pictures.push_back({std::string(look_of(_profile_id(animal)).art), _picture(_profile_id(animal), sprite->position)});
        sprite->is_gone = true;
        core_.remove(animal.id);
    }
    if (!recalled.animals.empty()) _notify_edit();
    return recalled;
}

bool Stage::send_back(const std::vector<whale_engine::AnimalState>& animals) {
    if (animal_count() + animals.size() > whale_engine::MAX_SCENE_ANIMALS) return false;
    core_.restore(animals);
    _notify_edit();
    return true;
}

void Stage::_carry_out(bool is_outside) {
    if (!on_carry_out) return;
    if (is_outside) on_carry_out(picture_at(_animal(drag_->id)->profile, drag_->position));
    else on_carry_out(std::nullopt);
}

const whale_engine::AnimalState* Stage::_animal_at(juce::Point<float> point) const {
    for (auto animal = animals_.rbegin(); animal != animals_.rend(); ++animal) {
        const Sprite* sprite = _sprite(animal->id);
        if (animal->is_leaving || sprite == nullptr) continue;
        if (_click_area(*animal, *sprite).contains(point)) return &*animal;
    }
    return nullptr;
}

void Stage::mouseDown(const juce::MouseEvent& event) {
    const whale_engine::AnimalState* animal = _animal_at(event.position);
    if (animal != nullptr) {
        const juce::Point<float> middle = _sprite(animal->id)->position;
        drag_ = Drag{animal->id, event.position - middle, middle, false, false};
        return;
    }
    for (const whale_engine::Medium medium : {whale_engine::Medium::water, whale_engine::Medium::air}) {
        const bool is_hit = medium == whale_engine::Medium::water ? StageBackdrop::is_on_hydrophone(frame_, event.position)
                                                                  : StageBackdrop::is_on_air_microphone(frame_, event.position);
        if (is_hit) core_.set_microphone(medium, !core_.is_microphone_on(medium));
    }
}

void Stage::mouseDrag(const juce::MouseEvent& event) {
    if (!drag_ || (!drag_->is_moving && event.getDistanceFromDragStart() <= DRAG_THRESHOLD)) return;
    const whale_engine::AnimalState* animal = _animal(drag_->id);
    if (animal == nullptr) return;
    drag_->is_moving = true;
    const juce::Point<float> point = event.position - drag_->grip;
    drag_->is_outside = !is_inside(event.position);
    drag_->position = drag_->is_outside ? point : juce::Point<float>(frame_.x_at(frame_.distance_at(point.x)), std::clamp(point.y, 10.0f, frame_.height - 10.0f));
    core_.hold(drag_->id, frame_.distance_at(point.x));
    _carry_out(drag_->is_outside);
}

void Stage::mouseUp(const juce::MouseEvent&) {
    if (!drag_) return;
    const Drag drag = *drag_;
    drag_.reset();
    _carry_out(false);
    const whale_engine::AnimalState* animal = _animal(drag.id);
    if (animal == nullptr) return;
    if (!drag.is_moving) return core_.set_muted(drag.id, !animal->is_muted);
    const std::size_t form = _form_at(animal->profile, drag.position.y);
    const double distance = frame_.distance_at(drag.position.x);
    if (drag.is_outside || form != animal->profile) {
        _sprite(drag.id)->is_gone = true;
        core_.remove(drag.id);
    } else {
        core_.place(drag.id, distance);
    }
    if (!drag.is_outside && form != animal->profile) {
        // Ice and water are two voices, so the seal goes and comes back as the other one.
        drops_.push_back({form, drag.position.y});
        core_.add(form, distance);
    }
    _notify_edit();
}

void Stage::mouseMove(const juce::MouseEvent& event) {
    const bool is_on_microphone = StageBackdrop::is_on_hydrophone(frame_, event.position) || StageBackdrop::is_on_air_microphone(frame_, event.position);
    if (_animal_at(event.position) != nullptr) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    else setMouseCursor(is_on_microphone ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void Stage::_notify_edit() const {
    if (on_edit) on_edit();
}

}  // namespace walsynth_autoplayer
