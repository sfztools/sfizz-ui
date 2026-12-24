// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Parameters.h"
#include <algorithm>

namespace sfizz2 {

const std::vector<Parameter>& allParameters()
{
    static const std::vector<Parameter> parameters = [] {
        using Kind = Parameter::Kind;
        constexpr uint32_t automatable = CLAP_PARAM_IS_AUTOMATABLE;
        constexpr uint32_t stepped = CLAP_PARAM_IS_STEPPED;

        std::vector<Parameter> list;
        auto control = [&list](clap_id id, Control target, const char* name, const char* unit, uint32_t flags, int decimals) {
            const ControlSpec& spec = controlSpec(target);
            list.push_back({ id, Kind::Control, static_cast<int>(target), name, unit,
                spec.min, spec.max, spec.fallback, flags, decimals });
        };
        control(0, Control::Volume, "Volume", "dB", automatable, 1);
        list.back().min = -60.0; // as in sfizz 1
        control(1, Control::Polyphony, "Polyphony", "", stepped, 0);
        list.push_back({ 2, Kind::Unused, 0, "Oversampling (unused)", "", 0.0, 3.0, 0.0, stepped, 0 });
        control(3, Control::PreloadSize, "Preload size", "", stepped, 0);
        control(4, Control::ScalaRootKey, "Scala root key", "", stepped, 0);
        control(5, Control::TuningFrequency, "Tuning frequency", "Hz", 0, 2);
        control(6, Control::StretchedTuning, "Stretched tuning", "", 0, 3);
        control(7, Control::SampleQuality, "Sample quality", "", stepped, 0);
        control(8, Control::OscillatorQuality, "Oscillator quality", "", stepped, 0);
        control(9, Control::FreewheelingSampleQuality, "Freewheeling sample quality", "", stepped, 0);
        control(10, Control::FreewheelingOscillatorQuality, "Freewheeling oscillator quality", "", stepped, 0);
        control(11, Control::SustainCancelsRelease, "Sustain cancels release", "", stepped, 0);
        list.push_back({ 12, Kind::Aftertouch, 0, "Aftertouch", "", 0.0, 1.0, 0.0, automatable, 3 });
        list.push_back({ 13, Kind::PitchBend, 0, "Pitch bend", "", -1.0, 1.0, 0.0, automatable, 3 });
        for (int cc = 0; cc < kNumCCs; ++cc)
            list.push_back({ kFirstControllerId + static_cast<clap_id>(cc), Kind::Controller, cc,
                nullptr, "", 0.0, 1.0, 0.0, automatable, 3 });

        // Since sfizz 2
        list.push_back({ 1000, Kind::Bypass, 0, "Bypass", "", 0.0, 1.0, 0.0,
            automatable | stepped | CLAP_PARAM_IS_BYPASS, 0 });
        control(1001, Control::LegacyLevels, "Legacy levels", "", stepped, 0);
        control(1002, Control::VelocityCurve, "Velocity curve", "", automatable, 2);
        return list;
    }();
    return parameters;
}

const Parameter* findParameter(const std::vector<Parameter>& parameters, clap_id id)
{
    const auto it = std::lower_bound(parameters.begin(), parameters.end(), id,
        [](const Parameter& parameter, clap_id value) { return parameter.id < value; });
    return (it != parameters.end() && it->id == id) ? &*it : nullptr;
}

} // namespace sfizz2
