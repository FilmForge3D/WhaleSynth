// A unit ("Laut") is the smallest piece of whale song: one sound of 0.5–20 s with its pitch
// contour, spectrum, excitation, pulsing, noise, formant movement and envelope (synthesis §2, §4).
// Plain data; until profile schema v1 the test units are written directly in C++.
#pragma once

#include <whale_engine/balloon_creak.hpp>
#include <whale_engine/bubble_burst.hpp>
#include <whale_engine/click_train.hpp>
#include <whale_engine/envelope.hpp>
#include <whale_engine/excitation_settings.hpp>
#include <whale_engine/formant_bank.hpp>
#include <whale_engine/modal_body.hpp>
#include <whale_engine/noise.hpp>
#include <whale_engine/oscillator_bank.hpp>
#include <whale_engine/pitch_contour.hpp>
#include <whale_engine/pulse_modulator.hpp>

#include <string_view>

namespace whale_engine {

// N5 second pitch (biphonation, e.g. bowhead whale): a second oscillator bank with its own
// contour and spectrum, independent of the first, sharing pulsing, noise, formants and envelope.
// Its contour's duration is always the unit's. N7b: its own pulsing and its own click group
// (burst pulses at its own pitch) act on it alone, then it joins the first voice's chain.
struct SecondPitchSettings {
    bool is_active = false;
    ContourSettings contour{.points = {Breakpoint{0.0, 0.0}, Breakpoint{1.0, 0.0}}};   // flat by default
    SpectrumSettings spectrum{};
    double level_db = 0.0;   // gain against the first bank
    double excitation_amount = 0.0;   // N12d: 0 = sine bank, 1 = the unit's source mixture (rough, not a whistle)
    PulseSettings pulse{.rate_hz = 0.0, .shape = 0.0, .depth = 0.0};   // N7b: depth or rate 0 = no pulsing
    ClickSettings clicks{};   // N7b: active = clicks (rate from its pitch = burst pulses); tone × tone level
};

// Complete description of one sound. The sounding part lasts contour.duration_s; the
// envelope's release tail follows after it.
struct Unit {
    std::string_view name;
    ContourSettings contour{};
    SpectrumSettings spectrum{};
    PulseSettings pulse{};
    double pulse_rate_end_hz = -1.0;   // < 0: rate stays constant; else glides to this rate
    NoiseSettings noise{};
    FormantSettings formants{};
    EnvelopeSettings envelope{};
    ExcitationSettings excitation{};   // amount 0 = oscillator bank only
    BubbleSettings bubbles{};          // G7: active = a bubble burst of contour.duration_s instead of a call
    ClickSettings clicks{};            // N2: active = clicks over contour.duration_s, mixed with the tone
    SecondPitchSettings second{};      // N5: active = a second bank added to the first
    CreakSettings creak{};             // N17: active = creaking skin over contour.duration_s, mixed with the tone
    BodySettings body{};               // N16: active = tone and clicks sound through a resonant object
};

}  // namespace whale_engine
