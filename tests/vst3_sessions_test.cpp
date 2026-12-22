// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Loads sessions saved by released VST3 plugins into the plugin that was just
// built, only using what a host can see. See tests/README.md.

#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace Steinberg;
namespace fs = std::filesystem;

// Hosts find the plugin of a saved session by these IDs, they must never change.
static const struct {
    const char* name;
    FUID cid;
} kPlugins[] = {
    { "sfizz", FUID(0xe8fab718, 0x15ed46e3, 0x8b598310, 0x1e12993f) },
    { "sfizz-multi", FUID(0xc9da9274, 0x43794873, 0xa900ed81, 0xd1946115) },
};

static std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

static void writeFile(const fs::path& path, const std::string& data)
{
    std::ofstream(path, std::ios::binary) << data;
}

// Parameters which are not at their default value, as "title = value". If they
// are not given as plain values, they are as displayed by the plugin.
static std::string describeParameters(Vst::IEditController& controller, bool plainValues)
{
    std::ostringstream out;
    for (int32 i = 0, n = controller.getParameterCount(); i < n; ++i) {
        Vst::ParameterInfo info {};
        if (controller.getParameterInfo(i, info) != kResultTrue)
            continue;
        const Vst::ParamValue value = controller.getParamNormalized(info.id);
        if (std::fabs(value - info.defaultNormalizedValue) < 1e-6)
            continue;
        out << VST3::StringConvert::convert(info.title) << " = ";
        if (plainValues) {
            char plain[64];
            std::snprintf(plain, sizeof(plain), "%.5g", controller.normalizedParamToPlain(info.id, value));
            out << plain << "\n";
        } else {
            Vst::String128 displayed {};
            controller.getParamStringByValue(info.id, value, displayed);
            out << VST3::StringConvert::convert(displayed) << "\n";
        }
    }
    return out.str();
}

struct Result {
    bool loaded = false;
    std::string parameters;
    std::string saved;
};

static Result loadSession(const VST3::Hosting::PluginFactory& factory, const FUID& cid, std::string session)
{
    Result result;
    Vst::HostApplication host;

    auto create = [&factory](const FUID& id) {
        TUID tuid;
        id.toTUID(tuid);
        return VST3::UID::fromTUID(tuid);
    };

    auto component = factory.createInstance<Vst::IComponent>(create(cid));
    if (!component || component->initialize(&host) != kResultOk) {
        std::fprintf(stderr, "Cannot create the component\n");
        return result;
    }

    // The controller may be a separate object, or the component itself
    FUnknownPtr<Vst::IEditController> controller(component);
    const bool separate = !controller;
    if (separate) {
        TUID controllerId;
        IPtr<Vst::IEditController> object;
        if (component->getControllerClassId(controllerId) == kResultTrue)
            object = factory.createInstance<Vst::IEditController>(VST3::UID::fromTUID(controllerId));
        if (!object || object->initialize(&host) != kResultOk) {
            std::fprintf(stderr, "Cannot create the controller\n");
            component->terminate();
            return result;
        }
        controller = object;
    }

    MemoryStream input(session.data(), TSize(session.size()));
    result.loaded = component->setState(&input) == kResultOk;
    input.seek(0, IBStream::kIBSeekSet, nullptr);
    // Without a separate controller, there is nothing more to load
    const tresult controllerLoaded = controller->setComponentState(&input);
    result.loaded = result.loaded && (controllerLoaded == kResultOk || (!separate && controllerLoaded == kNotImplemented));

    if (result.loaded) {
        result.parameters = describeParameters(*controller, separate); // clap-wrapper has no plain values
        MemoryStream output;
        if (component->getState(&output) == kResultOk)
            result.saved.assign(output.getData(), size_t(output.getSize()));
    }

    if (separate)
        controller->terminate();
    component->terminate();
    return result;
}

int main(int argc, char* argv[])
{
    const bool update = argc == 5 && std::string(argv[4]) == "--update";
    if (argc != 4 && !update) {
        std::fprintf(stderr, "Usage: %s <sfizz.vst3> <sessions directory> <results directory> [--update]\n", argv[0]);
        return 1;
    }

    std::string error;
    auto module = VST3::Hosting::Module::create(argv[1], error);
    if (!module) {
        std::fprintf(stderr, "Cannot load %s: %s\n", argv[1], error.c_str());
        return 1;
    }

    const fs::path results = fs::absolute(argv[3]);
    // Sessions refer to instruments relatively to this directory
    fs::current_path(argv[2]);

    std::vector<fs::path> sessions;
    for (const auto& entry : fs::directory_iterator("vst3")) {
        if (entry.path().extension() == ".vststate")
            sessions.push_back(entry.path());
    }
    std::sort(sessions.begin(), sessions.end());

    int failures = sessions.empty() ? 1 : 0;
    for (const fs::path& session : sessions) {
        const fs::path parametersFile = results / session.filename().replace_extension(".params");
        const fs::path savedFile = results / session.filename().replace_extension(".resaved");

        for (const auto& plugin : kPlugins) {
            const Result result = loadSession(module->getFactory(), plugin.cid, readFile(session));
            if (update && result.loaded) {
                writeFile(parametersFile, result.parameters);
                writeFile(savedFile, result.saved);
            }

            const char* problem = nullptr;
            if (!result.loaded)
                problem = "the session was rejected";
            else if (result.parameters != readFile(parametersFile))
                problem = "the parameters are different";
            else if (result.saved.empty() || result.saved != readFile(savedFile))
                problem = "the session saved again is different";

            std::printf("%s: %s in %s\n", problem ? "FAIL" : "ok",
                session.filename().string().c_str(), plugin.name);
            if (problem) {
                ++failures;
                std::printf("  %s, got:\n%s\n", problem, result.parameters.c_str());
            }
        }
    }

    return failures ? 1 : 0;
}
