// Parameter smoothing on the control grid: a new target is reached by a linear ramp over a
// fixed number of control ticks, so parameter jumps never click. Resettable to jump at once,
// e.g. when a unit starts.
#pragma once

namespace whale_engine {

// Linear ramp towards a target, advanced once per control tick.
class SmoothedValue {
public:
    // Ramp length in control ticks (at least 1); takes effect with the next target.
    void set_ramp_ticks(int ticks);

    // Jumps to `value` immediately, cancelling any ramp.
    void reset(double value);

    // Starts a ramp from the current value to `target`.
    void set_target(double target);

    // Moves one tick along the ramp and returns the new current value.
    double advance_tick();

    // Current value without advancing.
    double current() const;

    // Target of the running (or finished) ramp.
    double target() const;

private:
    int ramp_ticks_ = 1;
    int ticks_left_ = 0;
    double current_ = 0.0;
    double target_ = 0.0;
    double step_ = 0.0;
};

}  // namespace whale_engine
