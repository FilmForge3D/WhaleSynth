// Stage geometry; the numbers are those of mockup v5.
#include "stage_layout.hpp"

#include "species_table.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace walsynth_autoplayer {

namespace {

constexpr float NEAR_MARGIN = 200.0f, FAR_MARGIN = 60.0f;   // room for the boat, and for half an animal
constexpr float SURFACE_MARGIN = 45.0f, FLOOR_MARGIN = 40.0f;
constexpr double SHALLOWEST_M = 10.0, DEEPEST_M = 4000.0;
constexpr float SHALLOWEST_LANE = 0.5f / 11.0f;   // share of the depth above the shallowest species
constexpr float LANE_GAP = 62.0f;
// The abyss whale stands on its fins: the lowest lane ends that much higher.
constexpr std::string_view STANDS_ON_FLOOR = "sfx_abyss";
constexpr float FLOOR_LEGS = 44.0f;
constexpr double BODY_LENGTH = 170.0;
constexpr double FAR_SCALE = 0.45;
// Lanes in the air as shares of the sky's height: 30 and 38 of 150 in mockup v5.
constexpr double AIR_TOP = 30.0 / 150.0, AIR_LANE = 38.0 / 150.0;
constexpr float SEAL_LIFT = 14.0f;

constexpr float USUAL_SURFACE = 0.25f;
constexpr std::size_t MANY_LANES = 6;          // from here on the water gets every bit of height
constexpr double DEPTH_BELOW = 2.0;            // the picture ends at twice the deepest animal's depth
constexpr double SHALLOWEST_BOTTOM_M = 100.0;  // some depth even for dolphins alone
constexpr double EMPTY_BOTTOM_M = 500.0;
constexpr double FOLLOW_S = 1.0;               // time constant: 95 % of the way after 3 s
constexpr float ARRIVED = 0.0005f;             // then it stands still, so that large pictures are drawn once

const whale_engine::Profile* _profile(std::string_view id, const std::vector<whale_engine::Profile>& profiles) {
    const auto found = std::ranges::find(profiles, id, &whale_engine::Profile::id);
    return found == profiles.end() ? nullptr : &*found;
}

float _own_height(const Frame& frame, const whale_engine::Profile& profile) {
    const SpeciesLook& look = look_of(profile.id);
    if (look.habitat == Habitat::surface) return frame.surface_y() - SEAL_LIFT;
    return look.habitat == Habitat::air ? frame.y_of_air_lane(look.air_lane) : frame.y_of_depth(profile.display_depth_m);
}

// Moves neighbouring lanes, sorted from top to bottom, apart: first downwards, then back up from `bottom`.
void _spread(std::vector<float>& lanes, float top, float bottom) {
    if (lanes.empty()) return;
    const float gap = std::min(LANE_GAP, (bottom - top) / static_cast<float>(std::max<std::size_t>(1, lanes.size() - 1)));
    for (std::size_t index = 1; index < lanes.size(); ++index) lanes[index] = std::max(lanes[index], lanes[index - 1] + gap);
    lanes.back() = std::min(lanes.back(), bottom);
    for (std::size_t index = lanes.size() - 1; index > 0; --index) lanes[index - 1] = std::min(lanes[index - 1], lanes[index] - gap);
}

double _depth_share(double depth_m, double bottom_m) { return std::log(std::max(depth_m, SHALLOWEST_M) / SHALLOWEST_M) / std::log(bottom_m / SHALLOWEST_M); }

}  // namespace

float Frame::water_top() const { return surface_y() + SURFACE_MARGIN; }

float Frame::water_bottom() const { return height - FLOOR_MARGIN; }

float Frame::x_at(double distance) const { return NEAR_MARGIN + static_cast<float>(distance) * (width - FAR_MARGIN - NEAR_MARGIN); }

double Frame::distance_at(float x) const {
    return std::clamp(static_cast<double>((x - NEAR_MARGIN) / (width - FAR_MARGIN - NEAR_MARGIN)), 0.0, 1.0);
}

float Frame::y_of_depth(double depth_m) const {
    const float top = water_top() + SHALLOWEST_LANE * (water_bottom() - water_top());
    return std::lerp(top, water_bottom(), static_cast<float>(std::min(1.0, _depth_share(depth_m, view.bottom_m))));
}

float Frame::y_of_air_lane(double lane) const { return surface_y() * static_cast<float>(AIR_TOP + AIR_LANE * lane); }

float Frame::sea_share() const { return static_cast<float>(_depth_share(view.bottom_m, DEEPEST_M)); }

void Frame::follow(const View& aim, double seconds) {
    const double share = 1.0 - std::exp(-seconds / FOLLOW_S);
    const double depth_way = std::log(aim.bottom_m / view.bottom_m);
    const float surface_way = aim.surface_share - view.surface_share;
    if (std::abs(surface_way) < ARRIVED && std::abs(depth_way) < static_cast<double>(ARRIVED)) {
        view = aim;
        return;
    }
    view.surface_share += surface_way * static_cast<float>(share);
    view.bottom_m *= std::exp(depth_way * share);
}

std::vector<std::string> species_on_stage(const std::vector<whale_engine::AnimalState>& animals,
                                          const std::vector<whale_engine::Profile>& profiles, const std::string& extra) {
    std::vector<std::string> species;
    for (std::size_t index = 0; index < profiles.size(); ++index) {
        const bool is_present = profiles[index].id == extra || std::ranges::any_of(animals, [index](const whale_engine::AnimalState& animal) {
            return animal.profile == index && !animal.is_leaving;
        });
        if (is_present) species.push_back(profiles[index].id);
    }
    return species;
}

View view_for(const std::vector<std::string>& species, const std::vector<whale_engine::Profile>& profiles) {
    std::size_t in_air = 0, in_water = 0;
    double deepest_m = 0.0;
    for (const std::string& id : species) {
        const Habitat habitat = look_of(id).habitat;
        if (habitat == Habitat::air) ++in_air;
        if (habitat != Habitat::water) continue;
        ++in_water;
        deepest_m = std::max(deepest_m, _profile(id, profiles)->display_depth_m);
    }
    View view;
    view.bottom_m = in_water == 0 ? EMPTY_BOTTOM_M : std::clamp(DEPTH_BELOW * deepest_m, SHALLOWEST_BOTTOM_M, DEEPEST_M);
    if (in_air == 0) {
        view.surface_share = in_water >= MANY_LANES ? HIGHEST_SURFACE : USUAL_SURFACE;
    } else {
        const float air = static_cast<float>(in_air) / static_cast<float>(in_air + in_water);
        view.surface_share = std::lerp(USUAL_SURFACE, LOWEST_SURFACE, air);
    }
    return view;
}

float length_at(std::string_view profile, double distance) {
    return static_cast<float>(BODY_LENGTH * look_of(profile).size * (1.0 - (1.0 - FAR_SCALE) * distance));
}

float place_offset(std::string_view profile, std::size_t place) {
    constexpr std::array<float, whale_engine::MAX_GROUP_ANIMALS> OFFSETS = {0.0f, -0.11f, 0.1f, -0.05f};
    return look_of(profile).habitat == Habitat::surface ? 0.0f : OFFSETS[place % OFFSETS.size()];
}

Lanes::Lanes(const Frame& frame, std::vector<std::string> species, const std::vector<whale_engine::Profile>& profiles) : species_(std::move(species)) {
    for (const whale_engine::Profile& profile : profiles) heights_[profile.id] = _own_height(frame, profile);
    std::vector<const whale_engine::Profile*> in_water;
    for (const std::string& id : species_) {
        if (look_of(id).habitat == Habitat::water) in_water.push_back(_profile(id, profiles));
    }
    std::ranges::sort(in_water, {}, [](const whale_engine::Profile* profile) { return profile->display_depth_m; });
    std::vector<float> lanes;
    for (const whale_engine::Profile* profile : in_water) lanes.push_back(heights_[profile->id]);
    const bool is_someone_standing = std::ranges::find(species_, STANDS_ON_FLOOR) != species_.end();
    _spread(lanes, frame.water_top(), frame.water_bottom() - (is_someone_standing ? FLOOR_LEGS : 0.0f));
    for (std::size_t index = 0; index < lanes.size(); ++index) heights_[in_water[index]->id] = lanes[index];
}

float Lanes::y_of(std::string_view profile) const {
    const auto found = heights_.find(profile);
    return found == heights_.end() ? 0.0f : found->second;
}

}  // namespace walsynth_autoplayer
