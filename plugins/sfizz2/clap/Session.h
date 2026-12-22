// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Core.h"
#include <string>

namespace sfizz2 {

/**
 * @brief What the CLAP, VST3 and AU plugins save in a project
 *
 * The format continues the one of the VST3 and AU plugins of sfizz 1, which
 * went up to version 5, so that their projects still open.
 */
struct Session {
    State state;
    float controls[kNumControls];
    float aftertouch = 0.0f;
    float pitchBend = 0.0f;
    int oversampling = 0; // without effect, kept from the sessions of sfizz 1

    Session();
    float& control(Control control) { return controls[static_cast<uint32_t>(control)]; }
    float control(Control control) const { return controls[static_cast<uint32_t>(control)]; }

    std::string serialize() const;
    /// @return false if the data is not valid, which leaves the session as it was
    bool deserialize(const std::string& data);
};

} // namespace sfizz2
