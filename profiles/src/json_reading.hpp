// Private: reading JSON fields with range checks, shared by the profile and the scene loader. The
// first error wins and names the source, the field path and what was expected.
#pragma once

#include <whale_engine/profile.hpp>

#include <nlohmann/json.hpp>

#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace whale_profiles::reading {

using nlohmann::json;
using whale_engine::Range;

// Collects the first error, prefixed with the current path.
class Checker {
public:
    explicit Checker(std::string_view source) : source_(source) {}

    [[nodiscard]] bool is_ok() const { return error_.empty(); }
    [[nodiscard]] const std::string& error() const { return error_; }

    void set_path(std::string path) { path_ = std::move(path); }

    void fail(std::string_view field, std::string_view message) {
        if (!error_.empty()) return;
        std::string where = path_ + std::string(field);
        if (!where.empty() && where.back() == '.') where.pop_back();
        error_ = where.empty() ? std::format("{}: {}", source_, message) : std::format("{}: {}: {}", source_, where, message);
    }

    void range(std::string_view field, double value, Range allowed) {
        if (value >= allowed.low && value <= allowed.high) return;
        fail(field, std::format("expected {} to {}, got {}", allowed.low, allowed.high, value));
    }

    // A [low, high] pair inside `allowed` with low <= high.
    void interval(std::string_view field, Range value, Range allowed) {
        range(field, value.low, allowed);
        range(field, value.high, allowed);
        if (value.low > value.high) fail(field, "expected [low, high] with low <= high");
    }

private:
    std::string source_;
    std::string path_;
    std::string error_;
};

inline const json* member(const json& parent, const char* key) {
    const auto found = parent.find(key);
    return found == parent.end() ? nullptr : &*found;
}

// Reads `key` as a number into `value` if present.
inline void number(Checker& checker, const json& parent, const char* key, double& value) {
    const json* field = member(parent, key);
    if (field == nullptr) return;
    if (!field->is_number()) return checker.fail(key, "expected a number");
    value = field->get<double>();
}

// Reads `key` as [low, high] if present.
inline void pair(Checker& checker, const json& parent, const char* key, Range& value) {
    const json* field = member(parent, key);
    if (field == nullptr) return;
    if (!field->is_array() || field->size() != 2 || !(*field)[0].is_number() || !(*field)[1].is_number()) {
        return checker.fail(key, "expected [low, high]");
    }
    value = {(*field)[0].get<double>(), (*field)[1].get<double>()};
}

// Reads `key` as {"medianS", "sigma"} if present (G2); median in (0, max_median_s], sigma in [0, 3].
inline void log_normal(Checker& checker, const json& parent, const char* key, whale_engine::LogNormal& value,
                 double max_median_s) {
    const json* field = member(parent, key);
    if (field == nullptr) return;
    if (!field->is_object()) return checker.fail(key, "expected an object {medianS, sigma}");
    const json* median = member(*field, "medianS");
    const json* sigma = member(*field, "sigma");
    if (median == nullptr || sigma == nullptr || !median->is_number() || !sigma->is_number()) {
        return checker.fail(key, "expected numbers medianS and sigma");
    }
    value = {median->get<double>(), sigma->get<double>()};
    if (value.median_s <= 0.0) checker.fail(key, std::format("expected medianS above 0, got {}", value.median_s));
    checker.range(std::format("{}.medianS", key), value.median_s, {0.0, max_median_s});
    checker.range(std::format("{}.sigma", key), value.sigma, {0.0, 3.0});
}

// Reads a required non-empty string.
inline std::string text(Checker& checker, const json& parent, const char* key) {
    const json* field = member(parent, key);
    if (field == nullptr || !field->is_string() || field->get<std::string>().empty()) {
        checker.fail(key, "expected a non-empty string");
        return {};
    }
    return field->get<std::string>();
}

// Required object member; fails when missing or of another type.
inline const json* object(Checker& checker, const json& parent, const char* key) {
    const json* field = member(parent, key);
    if (field != nullptr && field->is_object()) return field;
    checker.fail(key, "expected an object");
    return nullptr;
}

// Required non-empty array member.
inline const json* array(Checker& checker, const json& parent, const char* key) {
    const json* field = member(parent, key);
    if (field != nullptr && field->is_array() && !field->empty()) return field;
    checker.fail(key, "expected a non-empty list");
    return nullptr;
}

// Reads `key` as true/false into `value` if present.
inline void boolean(Checker& checker, const json& parent, const char* key, bool& value) {
    const json* field = member(parent, key);
    if (field == nullptr) return;
    if (!field->is_boolean()) return checker.fail(key, "expected true or false");
    value = field->get<bool>();
}

}  // namespace whale_profiles::reading
