// ControlClock implementation.
#include <whale_engine/control_clock.hpp>

namespace whale_engine {

void ControlClock::reset() {
    offset_ = 0;
    ticks_ = 0;
}

bool ControlClock::is_at_tick() const { return offset_ == 0; }

int ControlClock::samples_to_next_tick() const { return CONTROL_BLOCK_SIZE - offset_; }

void ControlClock::advance(int samples) {
    const int total = offset_ + samples;
    ticks_ += static_cast<std::uint64_t>(total / CONTROL_BLOCK_SIZE);
    offset_ = total % CONTROL_BLOCK_SIZE;
}

std::uint64_t ControlClock::tick_count() const { return ticks_; }

}  // namespace whale_engine
