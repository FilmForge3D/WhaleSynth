// Poisson scheduling and mono rendering of the whale's bubble unit.
#include <whale_engine/bubble_burst.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Power ~ r^2 over the low radius, the ambience's BUBBLE_ENERGY_EXPONENT.
constexpr double ENERGY_EXPONENT = 2.0;
// Burst shape (user decision 2026-12-07: very dense in the middle): Gaussian rate over the unit,
// sd 0.133 of the duration, so the mean rate is about a third of the peak (0.133 x sqrt(2 pi)).
constexpr double BURST_WIDTH_OF_DURATION = 0.133;

}  // namespace

void BubbleBurst::prepare(double sample_rate, std::uint64_t seed) {
    sample_rate_ = sample_rate;
    random_ = Random(seed);
    rings_.fill(Ring{});
    elapsed_ = duration_samples_ = next_start_ = 0.0;
    started_ = dropped_ = 0;
}

void BubbleBurst::start(const BubbleSettings& settings, double duration_s, bool is_audible) {
    settings_ = settings;
    is_audible_ = is_audible;
    elapsed_ = 0.0;
    duration_samples_ = std::max(0.0, duration_s) * sample_rate_;
    next_start_ = -std::log(1.0 - random_.uniform()) / settings.rate_per_s * sample_rate_;
}

// `bell_share` (0..1) = the bell's height at this start; it lifts the upper radius towards the peak.
void BubbleBurst::_spawn(double bell_share) {
    ++started_;
    const double low_m = settings_.radius_low_mm / 1000.0;
    const double edge_m = settings_.radius_high_mm / 1000.0;
    const double peak_m = settings_.radius_peak_mm > 0.0 ? settings_.radius_peak_mm / 1000.0 : edge_m;
    const double high_m = edge_m * std::pow(peak_m / edge_m, bell_share);
    const double radius = low_m * std::pow(high_m / low_m, random_.uniform());
    const double quality = random_.uniform(BUBBLE_QUALITY_LOW, BUBBLE_QUALITY_HIGH);
    const double level_db = settings_.level_db + 10.0 * ENERGY_EXPONENT * std::log10(radius / low_m);
    const ShapedBubble shaped = shape_bubble(MINNAERT_CONSTANT_HZ_M / radius, quality, level_db, sample_rate_);
    for (Ring& slot : rings_) {
        if (slot.remaining != 0) continue;
        slot = {shaped.length, shaped.ring, is_audible_ ? shaped.amplitude : 0.0};
        return;
    }
    ++dropped_;
}

// Renders up to each bubble start and spawns it there, so slots free and fill in the same order for
// every block size (the sum order of the rings, and with it every bit, stays the same).
void BubbleBurst::render(float* output, int samples) {
    while (samples > 0) {
        while (next_start_ < duration_samples_ && std::floor(next_start_) <= elapsed_) {
            // Thinning: candidates come at the peak rate, each is kept with the bell's share.
            const double offset = (next_start_ / duration_samples_ - 0.5) / BURST_WIDTH_OF_DURATION;
            const double bell_share = std::exp(-0.5 * offset * offset);
            if (random_.uniform() < bell_share) _spawn(bell_share);
            next_start_ += -std::log(1.0 - random_.uniform()) / settings_.rate_per_s * sample_rate_;
        }
        int chunk = samples;
        if (next_start_ < duration_samples_) chunk = std::min(chunk, static_cast<int>(std::floor(next_start_) - elapsed_));
        _render_rings(output, chunk);
        output += chunk;
        samples -= chunk;
        elapsed_ += chunk;
    }
}

void BubbleBurst::_render_rings(float* output, int samples) {
    for (Ring& slot : rings_) {
        if (slot.remaining == 0) continue;
        const int count = std::min(samples, slot.remaining);
        for (int index = 0; index < count; ++index) output[index] += static_cast<float>(slot.amplitude * slot.ring.next());
        slot.remaining -= count;
    }
}

}  // namespace whale_engine
