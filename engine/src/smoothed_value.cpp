// SmoothedValue implementation.
#include <whale_engine/smoothed_value.hpp>

namespace whale_engine {

void SmoothedValue::set_ramp_ticks(int ticks) { ramp_ticks_ = ticks < 1 ? 1 : ticks; }

void SmoothedValue::reset(double value) {
    current_ = value;
    target_ = value;
    step_ = 0.0;
    ticks_left_ = 0;
}

void SmoothedValue::set_target(double target) {
    target_ = target;
    ticks_left_ = ramp_ticks_;
    step_ = (target_ - current_) / ramp_ticks_;
}

double SmoothedValue::advance_tick() {
    if (ticks_left_ > 0) {
        --ticks_left_;
        // Land exactly on the target at the end, free of accumulated rounding.
        current_ = ticks_left_ == 0 ? target_ : current_ + step_;
    }
    return current_;
}

double SmoothedValue::current() const { return current_; }

double SmoothedValue::target() const { return target_; }

}  // namespace whale_engine
