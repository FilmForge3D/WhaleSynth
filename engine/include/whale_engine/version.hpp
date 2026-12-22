// Build identity of the whale engine library, shared by every front end
// (plugin, renderer, lab, autoplayer) so reports and logs name the same version.
#pragma once

#include <string_view>

namespace whale_engine {

// Returns the project version string, e.g. "0.1.0".
[[nodiscard]] std::string_view version() noexcept;

}  // namespace whale_engine
