// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <clap/factory/preset-discovery.h>

namespace sfizz2 {

/// Lets the host list the instruments found in the SFZ folders of the user
extern const clap_preset_discovery_factory kPresetDiscoveryFactory;

} // namespace sfizz2
