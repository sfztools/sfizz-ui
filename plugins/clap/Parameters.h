// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Types.h"
#include "Format.h"
#include <string>
#include <vector>

namespace sfizz2 {

/**
 * @brief A parameter shown by the host
 *
 * Projects refer to them by ID, and to their range for the AU plugin: neither
 * must change. Those below 1000 are the ones of the VST3 plugin of sfizz 1.
 */
struct Parameter {
    enum class Kind {
        Control, // a control of the core
        Bypass, // the opposite of `Control::Enabled`
        Aftertouch,
        PitchBend,
        Controller, // MIDI controller
        Unused,
    };

    clap_id id;
    Kind kind;
    int target; // the control or the controller, if any
    const char* name;
    const char* unit;
    double min, max, fallback;
    uint32_t flags; // clap_param_info_flags
    int decimals; // when displayed
};

constexpr clap_id kFirstControllerId = 14;

/// The parameters in the order shown by the host, which must not change either
const std::vector<Parameter>& allParameters();

/// Find a parameter in a list where the IDs increase, or null
const Parameter* findParameter(const std::vector<Parameter>& parameters, clap_id id);

} // namespace sfizz2
