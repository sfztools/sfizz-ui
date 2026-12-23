// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "PresetDiscovery.h"
#include "../platform/SfizzFileScan.h"
#include "Ids.h"
#include <absl/strings/match.h>
#include <cstring>
#include <memory>
#include <set>
#include <string>

namespace sfizz2 {

namespace {

    const clap_preset_discovery_provider_descriptor kProviderDescriptor = {
        CLAP_VERSION, "tools.sfz.sfizz.instruments", "SFZ instruments", kVendor
    };

    /// The folders at the top of the SFZ folders are libraries of instruments
    struct Provider {
        clap_preset_discovery_provider clap;
        const clap_preset_discovery_indexer* indexer;
        std::set<std::string> libraries; // their path, which is also their ID
    };

    Provider& self(const clap_preset_discovery_provider* provider) { return *static_cast<Provider*>(provider->provider_data); }

    bool hasInstrument(const fs::path& directory)
    {
        std::error_code ec;
        int count = 0;
        for (fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (absl::EqualsIgnoreCase(pathToUtf8(it->path().extension()), ".sfz"))
                return true;
            if (++count == 10000) // most likely one, with many samples
                return true;
        }
        return false;
    }

    void declareLibraries(Provider& provider, const fs::path& root)
    {
        std::error_code ec;
        for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code entryError;
            if (!it->is_directory(entryError) || !hasInstrument(it->path()))
                continue;
            const std::string id = pathToUtf8(it->path().lexically_normal());
            if (provider.libraries.count(id) != 0) // the same folder by two paths
                continue;
            const std::string name = pathToUtf8(it->path().filename());
            const clap_preset_discovery_soundpack soundpack = { CLAP_PRESET_DISCOVERY_IS_USER_CONTENT,
                id.c_str(), name.c_str(), nullptr, nullptr, nullptr, nullptr, CLAP_TIMESTAMP_UNKNOWN };
            if (provider.indexer->declare_soundpack(provider.indexer, &soundpack))
                provider.libraries.insert(id);
        }
    }

    bool init(const clap_preset_discovery_provider* clapProvider)
    {
        Provider& provider = self(clapProvider);
        const clap_preset_discovery_indexer* indexer = provider.indexer;
        const clap_preset_discovery_filetype filetype = { "SFZ", "SFZ instrument", "sfz" };
        if (!indexer->declare_filetype(indexer, &filetype))
            return false;

        try {
            for (const fs::path& path : SfizzPaths::getSfzSearchPaths()) {
                std::error_code ec;
                if (!fs::is_directory(path, ec))
                    continue;
                const std::string name = pathToUtf8(path.filename());
                const std::string text = pathToUtf8(path);
                const clap_preset_discovery_location location = { CLAP_PRESET_DISCOVERY_IS_USER_CONTENT,
                    name.empty() ? text.c_str() : name.c_str(), CLAP_PRESET_DISCOVERY_LOCATION_FILE, text.c_str() };
                if (!indexer->declare_location(indexer, &location))
                    continue;
                declareLibraries(provider, path);
            }
        } catch (const std::exception&) {
            return false; // such as without a home directory
        }
        return true;
    }

    bool getMetadata(const clap_preset_discovery_provider* provider, uint32_t kind, const char* location,
        const clap_preset_discovery_metadata_receiver* receiver)
    {
        if (kind != CLAP_PRESET_DISCOVERY_LOCATION_FILE || !location)
            return false;
        const fs::path path = utf8ToPath(location).lexically_normal();
        const std::string name = pathToUtf8(path.stem());
        if (!receiver->begin_preset(receiver, name.c_str(), nullptr))
            return false;
        for (const char* id : { kStereoId, kMultiId }) {
            const clap_universal_plugin_id pluginId = { "clap", id };
            receiver->add_plugin_id(receiver, &pluginId);
        }

        // Its library, and the folder in this library if any
        for (fs::path folder = path.parent_path(); folder.has_relative_path(); folder = folder.parent_path()) {
            const std::string id = pathToUtf8(folder);
            if (self(provider).libraries.count(id) == 0)
                continue;
            receiver->set_soundpack_id(receiver, id.c_str());
            const std::string inside = pathToUtf8(path.parent_path().lexically_relative(folder));
            if (inside != ".")
                receiver->add_extra_info(receiver, "Folder", inside.c_str());
            break;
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
        auto* provider = new Provider;
        provider->indexer = indexer;
        provider->clap = {
            &kProviderDescriptor,
            provider,
            init,
            [](const clap_preset_discovery_provider* provider) { delete &self(provider); },
            getMetadata,
            [](const clap_preset_discovery_provider*, const char*) -> const void* { return nullptr; },
        };
        return &provider->clap;
    },
};

} // namespace sfizz2
