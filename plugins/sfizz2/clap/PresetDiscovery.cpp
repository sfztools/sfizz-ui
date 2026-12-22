// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "PresetDiscovery.h"
#include "Ids.h"
#include "plugin/SfizzFileScan.h"
#include <cstring>
#include <memory>

namespace sfizz2 {

namespace {

    const clap_preset_discovery_provider_descriptor kProviderDescriptor = {
        CLAP_VERSION, "tools.sfz.sfizz.instruments", "SFZ instruments", kVendor
    };

    bool init(const clap_preset_discovery_provider* provider)
    {
        const auto* indexer = static_cast<const clap_preset_discovery_indexer*>(provider->provider_data);
        const clap_preset_discovery_filetype filetype = { "SFZ", "SFZ instrument", "sfz" };
        if (!indexer->declare_filetype(indexer, &filetype))
            return false;

        try {
            for (const fs::path& path : SfizzPaths::getSfzSearchPaths()) {
                std::error_code ec;
                if (!fs::is_directory(path, ec))
                    continue;
                const std::string name = path.filename().u8string();
                const std::string text = path.u8string();
                const clap_preset_discovery_location location = { CLAP_PRESET_DISCOVERY_IS_USER_CONTENT,
                    name.empty() ? text.c_str() : name.c_str(), CLAP_PRESET_DISCOVERY_LOCATION_FILE, text.c_str() };
                indexer->declare_location(indexer, &location);
            }
        } catch (const std::exception&) {
            return false; // such as without a home directory
        }
        return true;
    }

    bool getMetadata(const clap_preset_discovery_provider*, uint32_t kind, const char* location,
        const clap_preset_discovery_metadata_receiver* receiver)
    {
        if (kind != CLAP_PRESET_DISCOVERY_LOCATION_FILE || !location)
            return false;
        const std::string name = fs::u8path(location).stem().u8string();
        if (!receiver->begin_preset(receiver, name.c_str(), nullptr))
            return false;
        for (const char* id : { kStereoId, kMultiId }) {
            const clap_universal_plugin_id pluginId = { "clap", id };
            receiver->add_plugin_id(receiver, &pluginId);
        }
        return true;
    }

} // namespace

const clap_preset_discovery_factory kPresetDiscoveryFactory = {
    [](const clap_preset_discovery_factory*) -> uint32_t { return 1; },
    [](const clap_preset_discovery_factory*, uint32_t index) {
        return index == 0 ? &kProviderDescriptor : nullptr;
    },
    [](const clap_preset_discovery_factory*, const clap_preset_discovery_indexer* indexer,
        const char* id) -> const clap_preset_discovery_provider* {
        if (std::strcmp(id, kProviderDescriptor.id))
            return nullptr;
        return new clap_preset_discovery_provider {
            &kProviderDescriptor,
            const_cast<clap_preset_discovery_indexer*>(indexer),
            init,
            [](const clap_preset_discovery_provider* provider) { delete provider; },
            getMetadata,
            [](const clap_preset_discovery_provider*, const char*) -> const void* { return nullptr; },
        };
    },
};

} // namespace sfizz2
