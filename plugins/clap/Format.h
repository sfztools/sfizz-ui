// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <clap/clap.h>

namespace sfizz2 {

/**
 * @brief What differs between the plugin formats, which are all made from the
 *        CLAP plugin
 */
struct Format {
    const char* name; // for the user
    /**
     * @brief Keep the parameters of sfizz 1 which have no effect anymore
     *
     * Some hosts save the index of the automated parameters, not their ID, so
     * the list must stay the same.
     */
    bool unusedParameters;
    /**
     * @brief Have the parameters range from 0 to 1, as in the AU plugin of
     *        sfizz 1. AU hosts save these values in the automation.
     */
    bool normalizedParameters;
    /**
     * @brief Let the host list the SFZ files of the user as presets
     *
     * The VST3 and AU wrappers would make a program list of them, whose order
     * changes along with the files.
     */
    bool presetDiscovery;
    /**
     * @brief Hide all the controllers until an instrument is loaded
     *
     * The other formats don't, in case a host does not notice when they are
     * shown again. Once an instrument is loaded, those it does not use are
     * hidden in all the formats.
     */
    bool hideControllersAtFirst;
    /**
     * @brief Only name the key switches, not the other keys
     *
     * The VST3 wrapper gives the named keys to the host as key switches.
     */
    bool keyswitchNamesOnly;
    /// Whether the host may render faster than real time
    bool offlineRendering;
};

constexpr Format kClapFormat {
    .name = "CLAP plugin",
    .unusedParameters = false,
    .normalizedParameters = false,
    .presetDiscovery = true,
    .hideControllersAtFirst = true,
    .keyswitchNamesOnly = false,
    .offlineRendering = true,
};
constexpr Format kVst3Format {
    .name = "VST3 plugin",
    .unusedParameters = true,
    .normalizedParameters = false,
    .presetDiscovery = false,
    .hideControllersAtFirst = false,
    .keyswitchNamesOnly = true,
    .offlineRendering = true,
};
constexpr Format kAuFormat {
    .name = "AU plugin",
    .unusedParameters = true,
    .normalizedParameters = true,
    .presetDiscovery = false,
    .hideControllersAtFirst = false,
    .keyswitchNamesOnly = false,
    .offlineRendering = true,
};
constexpr Format kStandaloneFormat {
    .name = "standalone",
    .unusedParameters = false,
    .normalizedParameters = false,
    .presetDiscovery = false,
    .hideControllersAtFirst = true,
    .keyswitchNamesOnly = false,
    .offlineRendering = false,
};

// Functions of the CLAP entry point. Each format has its own copy of the library.
bool initPlugin(const Format& format);
void deinitPlugin();
const void* pluginFactory(const char* id);

} // namespace sfizz2
