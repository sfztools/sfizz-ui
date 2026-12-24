// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Types.h"
#include <algorithm>
#include <cmath>

namespace sfizz2 {

namespace {

    // In the order of `Control`
    constexpr ControlSpec kControlSpecs[kNumControls] = {
        { 0.0f, -80.0f, 6.0f, false }, // volume
        { 64.0f, 1.0f, 256.0f, true }, // polyphony
        { 0.0f, 0.0f, 1.0f, true }, // sustain cancels release
        { 8192.0f, 1024.0f, 65536.0f, true }, // preload size
        { 2.0f, 0.0f, 10.0f, true }, // sample quality
        { 1.0f, 0.0f, 3.0f, true }, // oscillator quality
        { 10.0f, 0.0f, 10.0f, true }, // freewheeling sample quality
        { 3.0f, 0.0f, 3.0f, true }, // freewheeling oscillator quality
        { 440.0f, 300.0f, 500.0f, false }, // tuning frequency
        { 60.0f, 0.0f, 127.0f, true }, // Scala root key
        { 0.0f, 0.0f, 1.0f, false }, // stretched tuning
        { 0.0f, 0.0f, 1.0f, true }, // freewheeling
        { 0.0f, 0.0f, 1.0f, true }, // legacy levels
        { 1.0f, 0.0f, 1.0f, true }, // enabled
        { 0.0f, -1.0f, 1.0f, false }, // velocity curve
    };

} // namespace

const char* fileKindName(FileKind kind)
{
    static constexpr const char* names[kNumFiles] = { "SFZ file", "Scala file", "KBM file" };
    return names[enumIndex(kind)];
}

Settings::Settings()
{
    for (uint32_t i = 0; i < kNumControls; ++i)
        controls[i] = kControlSpecs[i].fallback;
}

const ControlSpec& controlSpec(Control control)
{
    return kControlSpecs[enumIndex(control)];
}

float validValue(Control control, float value)
{
    const ControlSpec& spec = controlSpec(control);
    value = std::isfinite(value) ? std::clamp(value, spec.min, spec.max) : spec.fallback;
    return spec.integer ? std::round(value) : value;
}

float curvedVelocity(float curve, float velocity)
{
    // Most instruments have no sample below the first MIDI velocity
    constexpr float lowest = 1.0f / 127.0f;
    if (curve == 0.0f || velocity <= lowest)
        return velocity;
    return std::max(lowest, std::pow(velocity, std::pow(3.0f, curve)));
}

} // namespace sfizz2
