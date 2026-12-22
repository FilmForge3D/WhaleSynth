// Profile accessors.
#include <whale_engine/profile.hpp>

namespace whale_engine {

Unit Profile::unit(std::size_t index) const {
    Unit copy = units.at(index).unit;
    copy.name = units[index].id;
    return copy;
}

std::size_t Profile::find_unit(std::string_view unit_id) const {
    for (std::size_t index = 0; index < units.size(); ++index) {
        if (units[index].id == unit_id) return index;
    }
    return units.size();
}

}  // namespace whale_engine
