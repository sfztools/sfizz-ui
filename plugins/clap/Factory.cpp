// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../core/PluginVersion.h"
#include "ClapPlugin.h"
#include "Ids.h"
#include "PresetDiscovery.h"
#include <clapwrapper/auv2.h>
#include <clapwrapper/vst3.h>
#include <cstring>

namespace sfizz2 {

namespace {

    const char* const kFeatures[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SAMPLER,
        CLAP_PLUGIN_FEATURE_STEREO, nullptr };

    clap_plugin_descriptor describe(const char* id, const char* name, const char* description)
    {
        return { CLAP_VERSION, id, name, kVendor, "https://sfztools.github.io/sfizz/", "https://sfztools.github.io/sfizz/",
            "https://github.com/sfztools/sfizz-plugins/issues", PluginVersion, description, kFeatures };
    }

    struct PluginType {
        clap_plugin_descriptor descriptor;
        int numOutputs;
        // Projects find the VST3 and AU plugins by these, they must never change.
        // The VST3 ones, and the subtype `samp`, are those of sfizz 1.
        array_of_16_bytes vst3Id;
        const char* auSubtype;
    };
    const PluginType kPluginTypes[] = {
        { describe(kStereoId, "sfizz", "SFZ sampler"), 1,
            COMPONENT_ID(0xe8fab718, 0x15ed46e3, 0x8b598310, 0x1e12993f), "samp" },
        { describe(kMultiId, "sfizz-multi", "SFZ sampler with 8 stereo outputs"), 8,
            COMPONENT_ID(0xc9da9274, 0x43794873, 0xa900ed81, 0xd1946115), "smul" },
    };
    constexpr uint32_t kNumPluginTypes = sizeof(kPluginTypes) / sizeof(kPluginTypes[0]);

    const Format* pluginFormat = &kClapFormat;

    const clap_plugin_factory kFactory = {
        [](const clap_plugin_factory*) { return kNumPluginTypes; },
        [](const clap_plugin_factory*, uint32_t index) {
            return index < kNumPluginTypes ? &kPluginTypes[index].descriptor : nullptr;
        },
        [](const clap_plugin_factory*, const clap_host* host, const char* id) -> const clap_plugin* {
            for (const PluginType& type : kPluginTypes) {
                if (!std::strcmp(id, type.descriptor.id))
                    return (new ClapPlugin(&type.descriptor, host, *pluginFormat, type.numOutputs))->clapPlugin();
            }
            return nullptr;
        },
    };

    const clap_plugin_factory_as_vst3 kVst3Factory = {
        kVendor, "https://sfztools.github.io/sfizz/", "mailto:" SFIZZ2_EMAIL,
        [](const clap_plugin_factory_as_vst3*, uint32_t index) -> const clap_plugin_info_as_vst3* {
            static const clap_plugin_info_as_vst3 infos[kNumPluginTypes] = {
                { kVendor, &kPluginTypes[0].vst3Id, "Instrument|Sampler" },
                { kVendor, &kPluginTypes[1].vst3Id, "Instrument|Sampler" },
            };
            return index < kNumPluginTypes ? &infos[index] : nullptr;
        },
        nullptr
    };

    const clap_plugin_factory_as_auv2 kAuFactory = {
        "Sfzt", kVendor,
        [](const clap_plugin_factory_as_auv2*, uint32_t index, clap_plugin_info_as_auv2* info) {
            if (index >= kNumPluginTypes)
                return false;
            std::strcpy(info->au_type, "aumu");
            std::strcpy(info->au_subt, kPluginTypes[index].auSubtype);
            return true;
        }
    };

} // namespace

bool initPlugin(const Format& format)
{
    pluginFormat = &format;
    return true;
}

ClapPlugin* createStandalonePlugin(const clap_host* host)
{
    return new ClapPlugin(&kPluginTypes[0].descriptor, host, kStandaloneFormat, kPluginTypes[0].numOutputs);
}

void deinitPlugin()
{
}

const void* pluginFactory(const char* id)
{
    if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_ID))
        return &kFactory;
    if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_INFO_VST3))
        return &kVst3Factory;
    if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_INFO_AUV2))
        return &kAuFactory;
    if (pluginFormat->presetDiscovery && (!std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID) || !std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT)))
        return &kPresetDiscoveryFactory;
    return nullptr;
}

} // namespace sfizz2
