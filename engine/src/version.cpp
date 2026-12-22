// Build identity of the whale engine library.
#include <whale_engine/version.hpp>

namespace whale_engine {

std::string_view version() noexcept {
    return WHALE_ENGINE_VERSION;
}

}  // namespace whale_engine
