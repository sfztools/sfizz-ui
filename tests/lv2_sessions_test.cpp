// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Loads sessions saved by released VST3 plugins into the plugin that was just
// Loads sessions saved by released LV2 plugins into the plugin that was just
// built, and checks that saving again gives the same thing. See tests/README.md.

#include <lilv/lilv.h>
#include <lv2/atom/atom.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/options/options.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static std::map<std::string, LV2_URID> uridMap;
static std::vector<const char*> uridUnmap;

static LV2_URID mapUri(LV2_URID_Map_Handle, const char* uri)
{
    auto it = uridMap.emplace(uri, LV2_URID(uridMap.size() + 1));
    if (it.second)
        uridUnmap.push_back(it.first->first.c_str());
    return it.first->second;
}

static const char* unmapUri(LV2_URID_Unmap_Handle, LV2_URID urid)
{
    return (urid > 0 && urid <= uridUnmap.size()) ? uridUnmap[urid - 1] : nullptr;
}

static LV2_Worker_Status scheduleWork(LV2_Worker_Schedule_Handle, uint32_t, const void*)
{
    return LV2_WORKER_SUCCESS;
}

struct Ports {
    const LilvPlugin* plugin;
    LilvWorld* world;
    std::vector<float> values;
};

static uint32_t portIndex(const Ports& ports, const char* symbol)
{
    LilvNode* node = lilv_new_string(ports.world, symbol);
    const LilvPort* port = lilv_plugin_get_port_by_symbol(ports.plugin, node);
    lilv_node_free(node);
    return port ? lilv_port_get_index(ports.plugin, port) : UINT32_MAX;
}

static void setPort(const char* symbol, void* data, const void* value, uint32_t size, uint32_t type)
{
    auto& ports = *static_cast<Ports*>(data);
    const uint32_t index = portIndex(ports, symbol);
    if (index == UINT32_MAX)
        std::printf("  the port %s does not exist anymore\n", symbol);
    else if (size == sizeof(float) && type == mapUri(nullptr, LV2_ATOM__Float))
        std::memcpy(&ports.values[index], value, size);
}

static const void* getPort(const char* symbol, void* data, uint32_t* size, uint32_t* type)
{
    auto& ports = *static_cast<Ports*>(data);
    *size = sizeof(float);
    *type = mapUri(nullptr, LV2_ATOM__Float);
    return &ports.values[portIndex(ports, symbol)];
}

// The lines of the state as text, sorted since the order is not meaningful
static std::vector<std::string> describeState(
    LilvWorld* world, LV2_URID_Map* map, LV2_URID_Unmap* unmap, const LilvState* state)
{
    std::vector<std::string> lines;
    char* text = lilv_state_to_string(world, map, unmap, state, "urn:session", nullptr);
    std::istringstream in(text ? text : "");
    lilv_free(text);

    std::string symbol;
    for (std::string line; std::getline(in, line);) {
        line.erase(0, line.find_first_not_of(" \t"));
        line.erase(line.find_last_not_of(" ;.\t") + 1);
        if (line.rfind("lv2:symbol", 0) == 0)
            symbol = line;
        else if (line.rfind("pset:value", 0) == 0)
            lines.push_back(symbol + " " + line);
        else if (line.find_first_not_of("[], ") != std::string::npos && line[0] != '@')
            lines.push_back(line);
    }
    std::sort(lines.begin(), lines.end());
    return lines;
}

static bool checkSession(LilvWorld* world, const fs::path& session)
{
    LV2_URID_Map map { nullptr, &mapUri };
    LV2_URID_Unmap unmap { nullptr, &unmapUri };
    LV2_Worker_Schedule schedule { nullptr, &scheduleWork };
    const LV2_Feature mapFeature { LV2_URID__map, &map };
    const LV2_Feature unmapFeature { LV2_URID__unmap, &unmap };
    const LV2_Feature scheduleFeature { LV2_WORKER__schedule, &schedule };
    const LV2_Feature boundedFeature { LV2_BUF_SIZE__boundedBlockLength, nullptr };
    const LV2_Feature* features[] = {
        &mapFeature, &unmapFeature, &scheduleFeature, &boundedFeature, nullptr
    };

    LilvState* state = lilv_state_new_from_file(world, &map, nullptr, session.string().c_str());
    if (!state) {
        std::printf("  the session cannot be read\n");
        return false;
    }

    const LilvPlugin* plugin = lilv_plugins_get_by_uri(
        lilv_world_get_all_plugins(world), lilv_state_get_plugin_uri(state));
    LilvInstance* instance = plugin ? lilv_plugin_instantiate(plugin, 48000.0, features) : nullptr;
    if (!instance) {
        std::printf("  the plugin of the session cannot be created\n");
        lilv_state_free(state);
        return false;
    }

    Ports ports { plugin, world, std::vector<float>(lilv_plugin_get_num_ports(plugin)) };
    lilv_plugin_get_port_ranges_float(plugin, nullptr, nullptr, ports.values.data());
    lilv_state_restore(state, instance, &setPort, &ports, 0, features);

    LilvState* saved = lilv_state_new_from_instance(plugin, instance, &map,
        nullptr, nullptr, nullptr, nullptr, &getPort, &ports, LV2_STATE_IS_POD, features);

    const auto expected = describeState(world, &map, &unmap, state);
    std::vector<std::string> actual;
    if (saved)
        actual = describeState(world, &map, &unmap, saved);

    const bool same = !expected.empty() && expected == actual;
    if (!same) {
        std::printf("  the session saved again is different\n");
        for (const std::string& line : expected) {
            if (!std::binary_search(actual.begin(), actual.end(), line))
                std::printf("  - %s\n", line.c_str());
        }
        for (const std::string& line : actual) {
            if (!std::binary_search(expected.begin(), expected.end(), line))
                std::printf("  + %s\n", line.c_str());
        }
    }

    lilv_state_free(saved);
    lilv_instance_free(instance);
    lilv_state_free(state);
    return same;
}

int main(int argc, char* argv[])
{
    if (argc != 3) {
        std::fprintf(stderr, "Usage: %s <sfizz.lv2> <sessions directory>\n", argv[0]);
        return 1;
    }

    LilvWorld* world = lilv_world_new();
    const std::string bundle = (fs::absolute(argv[1]) / "").string();
    LilvNode* bundleUri = lilv_new_file_uri(world, nullptr, bundle.c_str());
    lilv_world_load_bundle(world, bundleUri);
    lilv_node_free(bundleUri);

    std::vector<fs::path> sessions;
    for (const auto& entry : fs::directory_iterator(fs::absolute(argv[2]) / "lv2")) {
        if (entry.path().extension() == ".ttl")
            sessions.push_back(entry.path());
    }
    std::sort(sessions.begin(), sessions.end());

    int failures = sessions.empty() ? 1 : 0;
    for (const fs::path& session : sessions) {
        const bool ok = checkSession(world, session);
        std::printf("%s: %s\n", ok ? "ok" : "FAIL", session.filename().string().c_str());
        failures += !ok;
    }

    lilv_world_free(world);
    return failures ? 1 : 0;
}
