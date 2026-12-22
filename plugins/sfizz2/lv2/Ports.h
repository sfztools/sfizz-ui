// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Lv2Ids.h"
#include "../core/Core.h"
#include <lv2/urid/urid.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace sfizz2 {

/// What a port is used for
struct Port {
    enum Role {
        EventsIn,
        EventsOut,
        Audio, // `number` is the channel
        ControlIn, // `control`, with the value encoded as `scale`
        ActiveVoices,
        NumCurves,
        NumMasters,
        NumGroups,
        NumRegions,
        NumSamples,
        Unused,
    } role;

    enum Scale {
        Plain,
        // Index of a power of two. REAPER can only list the choices of a port
        // whose values follow each other from the minimum.
        VoicesIndex,
        PreloadIndex,
    } scale
        = Plain;

    int number = 0;
    Control control = Control::Volume;

    float decode(float value) const
    {
        switch (scale) {
        case VoicesIndex:
            return std::ldexp(8.0f, static_cast<int>(std::lround(std::clamp(value, 0.0f, 5.0f))));
        case PreloadIndex:
            return std::ldexp(1024.0f, static_cast<int>(std::lround(std::clamp(value, 0.0f, 6.0f))));
        default:
            return value;
        }
    }

    float encode(float value) const
    {
        switch (scale) {
        case VoicesIndex:
            return std::clamp(std::round(std::log2(value / 8.0f)), 0.0f, 5.0f);
        case PreloadIndex:
            return std::clamp(std::round(std::log2(value / 1024.0f)), 0.0f, 6.0f);
        default:
            return value;
        }
    }
};

/// One of the plugins of the bundle. They only differ by their ports, and by the
/// URIs of their properties.
struct Variant {
    const char* uri;
    bool sfizz1; // a plugin of sfizz 1, for its sessions
    int channels;
    std::vector<Port> ports; // must match the Turtle file
};

inline std::vector<Port> makePorts(bool sfizz1, int channels)
{
    std::vector<Port> ports { { Port::EventsIn }, { Port::EventsOut } };
    for (int c = 0; c < channels; ++c)
        ports.push_back({ Port::Audio, Port::Plain, c });
    const auto add = [&](Control control, Port::Scale scale = Port::Plain) {
        ports.push_back({ Port::ControlIn, scale, 0, control });
    };

    if (sfizz1) {
        add(Control::Volume);
        add(Control::Polyphony);
        ports.push_back({ Port::Unused }); // oversampling, without effect since 1.0
        add(Control::PreloadSize);
        add(Control::Freewheeling);
        add(Control::ScalaRootKey);
        add(Control::TuningFrequency);
        add(Control::StretchedTuning);
        add(Control::SampleQuality);
        add(Control::OscillatorQuality);
        for (Port::Role role : { Port::ActiveVoices, Port::NumCurves, Port::NumMasters,
                 Port::NumGroups, Port::NumRegions, Port::NumSamples })
            ports.push_back({ role });
        add(Control::FreewheelingSampleQuality);
        add(Control::FreewheelingOscillatorQuality);
        add(Control::SustainCancelsRelease);
    } else {
        add(Control::Volume);
        add(Control::Polyphony, Port::VoicesIndex);
        add(Control::SustainCancelsRelease);
        add(Control::PreloadSize, Port::PreloadIndex);
        add(Control::SampleQuality);
        add(Control::OscillatorQuality);
        add(Control::TuningFrequency);
        add(Control::ScalaRootKey);
        add(Control::StretchedTuning);
        add(Control::Freewheeling);
        add(Control::LegacyLevels);
        add(Control::Enabled);
        ports.push_back({ Port::ActiveVoices });
    }
    return ports;
}

inline const std::vector<Variant>& variants()
{
    static const std::vector<Variant> all {
        { SFIZZ2_URI, false, 2, makePorts(false, 2) },
        { SFIZZ2_MULTI_URI, false, 16, makePorts(false, 16) },
        { SFIZZ1_URI, true, 2, makePorts(true, 2) },
        { SFIZZ1_MULTI_URI, true, 16, makePorts(true, 16) },
    };
    return all;
}

/// Properties of sfizz 1 or 2
struct Properties {
    LV2_URID files[kNumFiles]; // 0 for those which don't exist
    LV2_URID description;
    LV2_URID lastKeyswitch;
    std::vector<LV2_URID> controllers;

    Properties(LV2_URID_Map* m, bool sfizz1)
    {
        const auto map = [m](const char* uri) { return m->map(m->handle, uri); };
        files[0] = map(sfizz1 ? SFIZZ1__sfzFile : SFIZZ2__sfzFile);
        files[1] = map(sfizz1 ? SFIZZ1__scalaFile : SFIZZ2__scalaFile);
        files[2] = sfizz1 ? 0 : map(SFIZZ2__kbmFile);
        description = map(sfizz1 ? SFIZZ1__description : SFIZZ2__description);
        lastKeyswitch = map(sfizz1 ? SFIZZ1__lastKeyswitch : SFIZZ2__lastKeyswitch);
        for (int cc = 0; cc < kNumCCs; ++cc) {
            char uri[128];
            std::snprintf(uri, sizeof(uri), "%s#cc%03d", sfizz1 ? SFIZZ1_URI : SFIZZ2_URI, cc);
            controllers.push_back(map(uri));
        }
    }
};

/// Header of a part of the description of the instrument, for the UI
struct DescriptionPart {
    uint32_t serial; // of the description
    uint32_t total; // size of the whole
    uint32_t offset; // of this part
};

} // namespace sfizz2
