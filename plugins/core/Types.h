// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The files, controls and events which the plugin formats exchange with the core

#pragma once
#include "sfizz/Config.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sfizz2 {

constexpr int kNumCCs = sfz::config::numCCs;
constexpr int kMaxChannels = 16;
constexpr size_t kMaxPathSize = 4096;

/// To use an enumeration as the index of an array
template <class Enum>
constexpr uint32_t enumIndex(Enum value) { return static_cast<uint32_t>(value); }

enum class FileKind : uint32_t {
    Sfz, // the instrument
    Scala, // its tuning
    Kbm, // keyboard mapping of this tuning
};
constexpr uint32_t kNumFiles = 3;
constexpr FileKind kAllFiles[kNumFiles] = { FileKind::Sfz, FileKind::Scala, FileKind::Kbm };
/// Such as "SFZ file"
const char* fileKindName(FileKind kind);

struct FileStatus {
    std::string path;
    bool failed = false; // could not be loaded
};

enum class Control : uint32_t {
    Volume, // dB
    Polyphony, // voices
    SustainCancelsRelease,
    PreloadSize, // floats
    SampleQuality,
    OscillatorQuality,
    FreewheelingSampleQuality,
    FreewheelingOscillatorQuality,
    TuningFrequency, // Hz
    ScalaRootKey,
    StretchedTuning,
    Freewheeling,
    LegacyLevels,
    Enabled,
    VelocityCurve, // from -1 (soft) to 1 (hard)
};
constexpr uint32_t kNumControls = 15;

struct ControlSpec {
    float fallback; // default value, also used for non-finite input
    float min;
    float max;
    bool integer; // rounded to the nearest integer, toggles included
};
const ControlSpec& controlSpec(Control control);
/// The nearest value which the control accepts
float validValue(Control control, float value);
/// Number at the beginning of a text, with a point or a comma, whatever the language of the host
std::optional<float> parseNumber(const std::string& text);
/// As it is shown to the user: "Soft 50", "Linear" or "Hard 50"
std::string velocityCurveText(float value);
/// The same in the other direction, or a number from -100 to 100
std::optional<float> parseVelocityCurve(const std::string& text);

/**
 * @brief Default value of a controller which the instrument does not use.
 *
 * The synth has the expression at its maximum. Whether it is used depends on the
 * legacy levels, which must not change its value.
 */
constexpr float unusedControllerDefault(int cc) { return cc == 11 ? 1.0f : 0.0f; }

/// The value of all the controls, and of what else a host can set
struct Settings {
    float controls[kNumControls];
    float aftertouch = 0.0f; // from 0 to 1
    float pitchBend = 0.0f; // from -1 to 1

    Settings(); // default values
    float& control(Control control) { return controls[enumIndex(control)]; }
    float control(Control control) const { return controls[enumIndex(control)]; }
};

/// A field of the transport is only applied if its bit is set in `valid`.
struct Transport {
    enum : uint32_t {
        kBar = 1 << 0,
        kBarBeat = 1 << 1,
        kBeatsPerBar = 1 << 2,
        kBeatUnit = 1 << 3,
        kTempo = 1 << 4,
        kPlaying = 1 << 5,
        kAll = (1 << 6) - 1,
    };
    uint32_t valid = 0;
    int bar = 0;
    double barBeat = 0.0;
    int beatsPerBar = 4;
    int beatUnit = 4;
    float tempo = 120.0f;
    bool playing = false;
};

/// What a session holds, besides the controls
struct State {
    std::string files[kNumFiles]; // empty for the default
    std::vector<std::pair<int, float>> controllers;
    int lastKeyswitch = -1;
};

} // namespace sfizz2
