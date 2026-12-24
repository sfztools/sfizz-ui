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

std::optional<float> parseNumber(const std::string& text)
{
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
        ++i;
    const bool negative = i < text.size() && text[i] == '-';
    if (i < text.size() && (text[i] == '-' || text[i] == '+'))
        ++i;
    double number = 0.0;
    double unit = 1.0;
    bool digits = false, fraction = false;
    for (; i < text.size(); ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
            digits = true;
            number = 10.0 * number + (text[i] - '0');
            unit *= fraction ? 10.0 : 1.0;
        } else if (!fraction && (text[i] == '.' || text[i] == ',')) {
            fraction = true;
        } else {
            break;
        }
    }
    const float result = static_cast<float>(negative ? -number / unit : number / unit);
    return digits && std::isfinite(result) ? std::optional<float>(result) : std::nullopt;
}

std::string velocityCurveText(float value)
{
    const long curve = std::lround(value * 100.0f);
    return curve == 0 ? "Linear" : (curve < 0 ? "Soft " : "Hard ") + std::to_string(std::abs(curve));
}

std::optional<float> parseVelocityCurve(const std::string& text)
{
    if (text.find_first_of("lL") != std::string::npos)
        return 0.0f;
    const size_t start = text.find_first_of("+-.,0123456789");
    const std::optional<float> number = start != std::string::npos ? parseNumber(text.substr(start)) : std::nullopt;
    if (!number)
        return std::nullopt;
    float curve = *number / 100.0f;
    if (text.find_first_of("sS") != std::string::npos)
        curve = -std::abs(curve);
    else if (text.find_first_of("hH") != std::string::npos)
        curve = std::abs(curve);
    return validValue(Control::VelocityCurve, curve);
}

} // namespace sfizz2
