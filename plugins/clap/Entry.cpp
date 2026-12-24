// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// This file is built once for each plugin format.
// SFIZZ2_FORMAT is one of the constants of Format.h.

#include "Format.h"

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry = {
    CLAP_VERSION,
    [](const char*) { return sfizz2::initPlugin(sfizz2::SFIZZ2_FORMAT); },
    sfizz2::deinitPlugin,
    sfizz2::pluginFactory,
};
