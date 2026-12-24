// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Entry point of the LV2 plugins, and the functions which the host calls

#include "Lv2Plugin.h"
#include <lv2/core/lv2_util.h>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace sfizz2 {
namespace {

    char* mallocCopy(const std::string& text)
    {
        char* copy = static_cast<char*>(std::malloc(text.size() + 1));
        if (copy)
            std::memcpy(copy, text.c_str(), text.size() + 1);
        return copy;
    }

    Lv2Plugin& self(LV2_Handle handle) { return *static_cast<Lv2Plugin*>(handle); }

    LV2_Handle instantiate(const LV2_Descriptor* descriptor, double sampleRate, const char*, const LV2_Feature* const* featureList)
    {
        Lv2Plugin::Features features;
        // clang-format off
        const char* missing = lv2_features_query(featureList,
            LV2_LOG__log, &features.log, false,
            LV2_URID__map, &features.map, true,
            LV2_WORKER__schedule, &features.worker, true,
            LV2_OPTIONS__options, &features.options, false,
            LV2_MIDNAM__update, &features.midnam, false,
            LV2_INLINEDISPLAY__queue_draw, &features.inlineDisplay, false,
            MOD_HMI__WidgetControl, &features.hmi, false,
            static_cast<const char*>(nullptr));
        // clang-format on
        if (missing) {
            LV2_Log_Logger logger;
            lv2_log_logger_init(&logger, features.map, features.log);
            lv2_log_error(&logger, "[sfizz] Missing feature <%s>\n", missing);
            return nullptr;
        }

        for (const Variant& variant : variants()) {
            if (!std::strcmp(variant.uri, descriptor->URI))
                return new Lv2Plugin(variant, sampleRate, features);
        }
        return nullptr;
    }

    void connectPort(LV2_Handle handle, uint32_t port, void* data) { self(handle).connectPort(port, data); }
    void activate(LV2_Handle handle) { self(handle).activate(); }
    void run(LV2_Handle handle, uint32_t frames) { self(handle).run(frames); }
    void deactivate(LV2_Handle) { } // optional, but not all the hosts check it
    void cleanup(LV2_Handle handle) { delete &self(handle); }

    const void* extensionData(const char* uri)
    {
        static const LV2_Options_Interface options = {
            [](LV2_Handle, LV2_Options_Option*) -> uint32_t { return LV2_OPTIONS_ERR_UNKNOWN; }, // all come from the host
            [](LV2_Handle handle, const LV2_Options_Option* options) { return self(handle).setOptions(options); },
        };
        static const LV2_State_Interface state = {
            [](LV2_Handle handle, LV2_State_Store_Function store, LV2_State_Handle stateHandle, uint32_t,
                const LV2_Feature* const* features) { return self(handle).save(store, stateHandle, features); },
            [](LV2_Handle handle, LV2_State_Retrieve_Function retrieve, LV2_State_Handle stateHandle, uint32_t,
                const LV2_Feature* const* features) { return self(handle).restore(retrieve, stateHandle, features); },
        };
        static const LV2_Worker_Interface worker = {
            [](LV2_Handle handle, LV2_Worker_Respond_Function, LV2_Worker_Respond_Handle, uint32_t size, const void* data) {
                return self(handle).work(size, data);
            },
            [](LV2_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; }, // no response is sent
            nullptr,
        };
        static const LV2_Midnam_Interface midnam = {
            [](LV2_Handle handle) { return mallocCopy(self(handle).midnam()); },
            [](LV2_Handle handle) { return mallocCopy(self(handle).midnamModel()); },
            [](char* text) { std::free(text); },
        };
        static const LV2_Inline_Display_Interface inlineDisplay = {
            [](LV2_Handle handle, uint32_t width, uint32_t height) { return self(handle).renderDisplay(width, height); },
        };
        static const MOD_HMI_PluginNotification hmi = {
            [](LV2_Handle handle, uint32_t port, MOD_HMI_Addressing addressing, const MOD_HMI_AddressingInfo* info) {
                self(handle).hmiAddressed(port, addressing, info);
            },
            [](LV2_Handle handle, uint32_t port) { self(handle).hmiUnaddressed(port); },
        };

        const std::pair<const char*, const void*> interfaces[] = {
            { LV2_OPTIONS__interface, &options },
            { LV2_STATE__interface, &state },
            { LV2_WORKER__interface, &worker },
            { LV2_MIDNAM__interface, &midnam },
            { LV2_INLINEDISPLAY__interface, &inlineDisplay },
            { MOD_HMI__PluginNotification, &hmi },
        };
        for (const auto& [interfaceUri, data] : interfaces) {
            if (!std::strcmp(uri, interfaceUri))
                return data;
        }
        return nullptr;
    }

} // namespace
} // namespace sfizz2

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index)
{
    using namespace sfizz2;
    static const std::vector<LV2_Descriptor> descriptors = [] {
        std::vector<LV2_Descriptor> result;
        for (const Variant& variant : variants())
            result.push_back({ variant.uri, instantiate, connectPort, activate, run, deactivate, cleanup, extensionData });
        return result;
    }();
    return index < descriptors.size() ? &descriptors[index] : nullptr;
}
