// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include "Parameters.h"

#define TRIAL_URI "https://sfztools.github.io/plugins/sfizz-visage-trial"

namespace trial {

enum {
    kPortEvents,
    kPortLeft,
    kPortRight,
    kPortFirstParam,
    kPortVoices = kPortFirstParam + kNumParams,
    kPortLevelLeft,
    kPortLevelRight,
    kNumPorts,
};

} // namespace trial
