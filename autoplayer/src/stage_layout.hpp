// Geometry of the stage: the distance to the boat runs from left to right, every species has its
// lane, size shrinks with the distance. The frame says how large the stage is and which part of sky
// and sea it shows: it follows the species of the scene. Only numbers, no drawing. At its
// reference size with the whole sea in view it is mockup v5.
#pragma once

#include <whale_engine/profile.hpp>
#include <whale_engine/whale_group.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace walsynth_autoplayer {

// Reference size; the stage may be larger in either direction.
inline constexpr float STAGE_WIDTH = 1180.0f;
inline constexpr float STAGE_HEIGHT = 600.0f;
// Picture width per body length: the animals do not quite fill their 400 x 200 frame.
inline constexpr float ART_WIDTH = 1.12f;
// The surface stays between these shares of the stage's height, from the top.
inline constexpr float HIGHEST_SURFACE = 0.20f, LOWEST_SURFACE = 0.75f;

// Which part of sky and sea is in the picture.
struct View {
    float surface_share = 0.25f;   // height of the surface, from the top
    double bottom_m = 4000.0;      // display depth at the lower edge
};

struct Frame {
    float width = STAGE_WIDTH;
    float height = STAGE_HEIGHT;
    View view{};

    [[nodiscard]] float surface_y() const { return height * view.surface_share; }
    // Lanes in the water lie between these two.
    [[nodiscard]] float water_top() const;
    [[nodiscard]] float water_bottom() const;
    // Middle of an animal at `distance` (0..1), and back (clamped).
    [[nodiscard]] float x_at(double distance) const;
    [[nodiscard]] double distance_at(float x) const;
    // Height of a display depth, logarithmic, and of a lane in the air.
    [[nodiscard]] float y_of_depth(double depth_m) const;
    [[nodiscard]] float y_of_air_lane(double lane) const;
    // Share of the whole sea's depth, logarithmic, that is in the picture: 1 = down to the abyss.
    [[nodiscard]] float sea_share() const;
    // Glides towards `aim`; there after about 3 s.
    void follow(const View& aim, double seconds);
};

// Ids of the species on stage. `extra`: a species being dragged, or empty.
std::vector<std::string> species_on_stage(const std::vector<whale_engine::AnimalState>& animals,
                                          const std::vector<whale_engine::Profile>& profiles, const std::string& extra);
// The view that suits these species: more sky for animals of the air, no deeper than anyone swims.
View view_for(const std::vector<std::string>& species, const std::vector<whale_engine::Profile>& profiles);

// Body length on the stage.
float length_at(std::string_view profile, double distance);
// Vertical offset of a place within its group, in body lengths, so the bodies overlap in steps.
float place_offset(std::string_view profile, std::size_t place);

// Heights of the lanes of the species now on stage. Every species swims at its display depth; only
// where that gets too tight the lanes move apart, keeping their order.
class Lanes {
public:
    Lanes() = default;
    Lanes(const Frame& frame, std::vector<std::string> species, const std::vector<whale_engine::Profile>& profiles);
    [[nodiscard]] float y_of(std::string_view profile) const;
    // Ids of the species now on stage.
    [[nodiscard]] const std::vector<std::string>& species() const { return species_; }

private:
    std::vector<std::string> species_;
    std::map<std::string, float, std::less<>> heights_;   // of every profile, on stage or not
};

}  // namespace walsynth_autoplayer
