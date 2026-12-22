// Broadband bang (species plan N12a, catalogue gap L3): the right whale's gunshot, walrus knocks.
// A hit is a burst of coloured noise that falls exponentially, followed after a delay by a
// brighter, slowly decaying tail (the sea's answer). Measured on the North Atlantic right whale
// gunshot clip (DOSITS): the hit falls 45 dB in 50 ms (decay 10 ms), its octave levels peak at
// 250-1000 Hz and reach 16 kHz 17 dB lower; the tail arrives 0.18 s later, 12-25 dB down, nearly
// flat from 1 to 8 kHz, and falls about 40 dB per second (decay 0.2 s).
// Triggered by ClickTrain once per click; mono, accumulating, own random numbers, per-sample
// state only, so it is block-size independent and allocates nothing.
#pragma once

#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace whale_engine {

// Tails waiting for their delay: hits 60 ms apart with the loader's longest delay (1 s) need 16.
inline constexpr std::size_t MAX_WAITING_TAILS = 16;

// Bang part of a click (profile entry "clicks.bang"); decay_s 0 = no bang.
struct BangSettings {
    double decay_s = 0.0;          // time for the hit to fall by 1/e
    double level_db = 0.0;         // RMS of the hit at its start against the click's peak
    double centre_hz = 700.0;      // strongest octave of the hit; +3 / -3 dB per octave around it
    double tail_level_db = -120.0; // RMS of the tail at its start against the hit
    double tail_delay_s = 0.18;
    double tail_decay_s = 0.2;
    double tail_centre_hz = 0.0;   // strongest octave of the tail; 0 = 8 x the hit's
};

class Bang {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    // Takes new settings and falls silent.
    void start(const BangSettings& settings);
    // One hit of `amplitude` (RMS); a hit during another restarts its decay.
    void trigger(double amplitude);
    // Adds one sample; draws random numbers only while something sounds.
    void add_to(float& output);
    // True while a hit, a tail or a waiting tail remains.
    [[nodiscard]] bool is_running() const;

private:
    void _start_due_tails();

    double sample_rate_ = 48000.0;
    Random random_{0};
    BangSettings settings_{};
    double hit_ = 0.0;             // current RMS of hit and tail
    double tail_ = 0.0;
    double hit_fall_ = 0.0;        // factor per sample
    double tail_fall_ = 0.0;
    double hit_pole_ = 0.0;        // low-pass coefficients of hit and tail colour
    double tail_pole_ = 0.0;
    double hit_gain_ = 0.0;        // normalises the filtered noise to RMS 1
    double tail_gain_ = 0.0;
    double hit_state_ = 0.0;
    double tail_state_ = 0.0;
    std::array<double, MAX_WAITING_TAILS> waiting_samples_{};
    std::array<double, MAX_WAITING_TAILS> waiting_amplitude_{};
    std::size_t waiting_ = 0;
};

}  // namespace whale_engine
