// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Sessions of the LV2 plugin

#include "Lv2Plugin.h"
#if defined(SFIZZ2_LOCATE_FILES)
#include "../platform/LocateFile.h"
#else
namespace sfizz2 {
static void locateFile(std::string&) { }
}
#endif
#include <lv2/core/lv2_util.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace sfizz2 {

namespace {

    /// Converts the paths between the session and the machine
    class PathMapper {
    public:
        explicit PathMapper(const LV2_Feature* const* features)
            : map_(static_cast<LV2_State_Map_Path*>(lv2_features_data(features, LV2_STATE__mapPath)))
            , free_(static_cast<LV2_State_Free_Path*>(lv2_features_data(features, LV2_STATE__freePath)))
        {
        }

        bool toSession(std::string& path) const { return !map_ || convert(map_->abstract_path, path); }
        bool toMachine(std::string& path) const { return !map_ || convert(map_->absolute_path, path); }

    private:
        bool convert(char* (*function)(LV2_State_Map_Path_Handle, const char*), std::string& path) const
        {
            char* converted = function(map_->handle, path.c_str());
            if (!converted)
                return false;
            path = converted;
            // Without the feature, the paths are freed with free()
            if (free_)
                free_->free_path(free_->handle, converted);
            else
                std::free(converted);
            return true;
        }

        LV2_State_Map_Path* const map_;
        LV2_State_Free_Path* const free_;
    };

    // sfizz 1 saved the paths of the default files, which were in its bundle.
    bool isDefaultOfSfizz1(std::string path)
    {
        std::replace(path.begin(), path.end(), '\\', '/');
        for (const char* name : { "/Contents/Resources/DefaultInstrument.sfz", "/Contents/Resources/DefaultScale.scl" }) {
            const size_t size = std::strlen(name);
            if (path.size() >= size && path.compare(path.size() - size, size, name) == 0)
                return true;
        }
        return false;
    }

} // namespace

LV2_State_Status Lv2Plugin::save(LV2_State_Store_Function store, LV2_State_Handle handle, const LV2_Feature* const* features) const
{
    constexpr uint32_t flags = LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE;
    const State state = core_->state();
    const PathMapper mapper(features);

    for (uint32_t k = 0; k < kNumFiles; ++k) {
        std::string path = state.files[k];
        if (path.empty() || !properties_.files[k])
            continue;
        if (!mapper.toSession(path))
            return LV2_STATE_ERR_UNKNOWN;
        const LV2_State_Status status = store(handle, properties_.files[k], path.c_str(), path.size() + 1, uris_.atomPath, flags);
        if (status != LV2_STATE_SUCCESS)
            return status;
    }
    if (state.lastKeyswitch >= 0) {
        const int32_t key = state.lastKeyswitch;
        const LV2_State_Status status = store(handle, properties_.lastKeyswitch, &key, sizeof(key), uris_.atomInt, flags);
        if (status != LV2_STATE_SUCCESS)
            return status;
    }
    for (const auto& [cc, value] : state.controllers) {
        const LV2_State_Status status = store(handle, properties_.controllers[cc], &value, sizeof(value), uris_.atomFloat, flags);
        if (status != LV2_STATE_SUCCESS)
            return status;
    }
    return LV2_STATE_SUCCESS;
}

LV2_State_Status Lv2Plugin::restore(LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle, const LV2_Feature* const* features)
{
    // A host can replace a plugin of sfizz 1 by its successor, and give it the
    // same state.
    const auto get = [&](LV2_URID property, LV2_URID otherProperty, size_t& size, uint32_t& type) {
        const void* value = nullptr;
        for (LV2_URID key : { property, otherProperty }) {
            uint32_t flags = 0;
            if (!value && key)
                value = retrieve(handle, key, &size, &type, &flags);
        }
        return value;
    };

    const PathMapper mapper(features);
    State state;
    LV2_State_Status status = LV2_STATE_SUCCESS;
    size_t size = 0;
    uint32_t type = 0;
    for (uint32_t k = 0; k < kNumFiles; ++k) {
        const void* value = get(properties_.files[k], otherProperties_.files[k], size, type);
        if (!value || (type != uris_.atomPath && type != uris_.atomString))
            continue;
        const char* text = static_cast<const char*>(value);
        std::string path(text, strnlen(text, size));
        if (path.empty())
            continue;
        if (!mapper.toMachine(path))
            status = LV2_STATE_ERR_UNKNOWN;
        else if (!isDefaultOfSfizz1(path)) {
            // Such as when the host saved a link to a file which has moved
            locateFile(path);
            state.files[k] = std::move(path);
        }
    }

    if (const void* value = get(properties_.lastKeyswitch, otherProperties_.lastKeyswitch, size, type)) {
        if (type == uris_.atomInt && size == sizeof(int32_t))
            state.lastKeyswitch = *static_cast<const int32_t*>(value);
    }
    for (int cc = 0; cc < kNumCCs; ++cc) {
        const void* value = get(properties_.controllers[cc], otherProperties_.controllers[cc], size, type);
        if (value && type == uris_.atomFloat && size == sizeof(float))
            state.controllers.emplace_back(cc, *static_cast<const float*>(value));
    }

    // Hosts can wait for this function to return, Ardour with its window: `run` has
    // the worker load the files.
    core_->beginState(state);
    sessionToLoad_ = true;
    return status;
}

} // namespace sfizz2
