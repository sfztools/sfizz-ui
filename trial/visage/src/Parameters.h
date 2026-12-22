// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include <array>

namespace trial {

enum class ParamKind { Decibel, Pan, Choice, Controller };

struct ParamInfo {
    const char* symbol;
    const char* name;
    float min;
    float max;
    float def;
    ParamKind kind;
    int cc; // controller sent to sfizz, or -1
};

enum { kVolume, kPan, kInstrument, kFirstControl };
inline constexpr int kNumControls = 12;
inline constexpr int kNumParams = kFirstControl + kNumControls;

// lv2/trial.ttl lists the same parameters in the same order.
inline constexpr std::array<ParamInfo, kNumParams> kParams { {
    { "volume", "Volume", -60.0f, 6.0f, 0.0f, ParamKind::Decibel, -1 },
    { "pan", "Pan", -100.0f, 100.0f, 0.0f, ParamKind::Pan, 10 },
    { "instrument", "Instrument", 0.0f, 3.0f, 3.0f, ParamKind::Choice, 20 },
    { "cutoff", "Cutoff", 0.0f, 127.0f, 80.0f, ParamKind::Controller, 74 },
    { "resonance", "Resonance", 0.0f, 127.0f, 20.0f, ParamKind::Controller, 71 },
    { "attack", "Attack", 0.0f, 127.0f, 2.0f, ParamKind::Controller, 73 },
    { "decay", "Decay", 0.0f, 127.0f, 40.0f, ParamKind::Controller, 75 },
    { "sustain", "Sustain", 0.0f, 127.0f, 90.0f, ParamKind::Controller, 79 },
    { "release", "Release", 0.0f, 127.0f, 20.0f, ParamKind::Controller, 72 },
    { "vibrato", "Vibrato", 0.0f, 127.0f, 0.0f, ParamKind::Controller, 1 },
    { "vibrato_rate", "Vib. rate", 0.0f, 127.0f, 64.0f, ParamKind::Controller, 76 },
    { "detune", "Detune", 0.0f, 127.0f, 24.0f, ParamKind::Controller, 94 },
    { "noise", "Noise", 0.0f, 127.0f, 0.0f, ParamKind::Controller, 21 },
    { "sub", "Sub", 0.0f, 127.0f, 30.0f, ParamKind::Controller, 22 },
    { "velocity", "Velocity", 0.0f, 127.0f, 100.0f, ParamKind::Controller, 23 },
} };

inline constexpr std::array<const char*, 4> kInstruments { "Sine", "Triangle", "Square", "Saw" };

} // namespace trial
