// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Loads sessions saved by released VST3 plugins into the plugin that was just
// built, only using what a host can see. See tests/README.md.

#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstnoteexpression.h"
#include "pluginterfaces/vst/ivstunits.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif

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

// Remembers what the plugin asks the host to read again
class ComponentHandler : public Vst::IComponentHandler {
public:
    tresult PLUGIN_API beginEdit(Vst::ParamID) override { return kResultOk; }
    tresult PLUGIN_API performEdit(Vst::ParamID, Vst::ParamValue) override { return kResultOk; }
    tresult PLUGIN_API endEdit(Vst::ParamID) override { return kResultOk; }
    tresult PLUGIN_API restartComponent(int32 flags) override
    {
        restarts |= flags;
        return kResultOk;
    }
    tresult PLUGIN_API queryInterface(const TUID iid, void** object) override
    {
        QUERY_INTERFACE(iid, object, FUnknown::iid, Vst::IComponentHandler)
        QUERY_INTERFACE(iid, object, Vst::IComponentHandler::iid, Vst::IComponentHandler)
        *object = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; } // on the stack
    uint32 PLUGIN_API release() override { return 1; }

    std::atomic<int32> restarts { 0 }; // clap-wrapper has its own main thread on Linux
};

constexpr int32 kFrames = 512;

static bool activate(Vst::IComponent& component)
{
    FUnknownPtr<Vst::IAudioProcessor> processor(&component);
    Vst::ProcessSetup setup { Vst::kRealtime, Vst::kSample32, kFrames, 48000.0 };
    return processor && processor->setupProcessing(setup) == kResultOk && component.setActive(true) == kResultOk;
}

// The plugin loads the files of a session in the background, and tells the host
// about the instrument from the event loop of the main thread, once it is active.
static bool waitForInstrument(const ComponentHandler& handler)
{
    constexpr int32 expected = Vst::kParamTitlesChanged | Vst::kKeyswitchChanged;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while ((handler.restarts & expected) != expected) {
        if (std::chrono::steady_clock::now() > end)
            return false;
#if defined(__APPLE__)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, false);
#else
#if defined(_WIN32)
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
#endif
    }
    return true;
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

    ComponentHandler handler;
    controller->setComponentHandler(&handler);
    MemoryStream input(session.data(), TSize(session.size()));
    result.loaded = component->setState(&input) == kResultOk;
    input.seek(0, IBStream::kIBSeekSet, nullptr);
    // Without a separate controller, there is nothing more to load
    const tresult controllerLoaded = controller->setComponentState(&input);
    result.loaded = result.loaded && (controllerLoaded == kResultOk || (!separate && controllerLoaded == kNotImplemented));

    if (result.loaded) {
        if (!separate && activate(*component)) { // sfizz 1 has loaded it already
            waitForInstrument(handler);
            component->setActive(false);
        }
        result.parameters = describeParameters(*controller, separate); // clap-wrapper has no plain values
        MemoryStream output;
        if (component->getState(&output) == kResultOk)
            result.saved.assign(output.getData(), size_t(output.getSize()));
    }

    controller->setComponentHandler(nullptr);
    if (separate)
        controller->terminate();
    component->terminate();
    return result;
}

// Flags of the parameter of a controller, or -1. Its title ends with its number.
static int32 controllerFlags(Vst::IEditController& controller, const std::string& cc)
{
    for (int32 i = 0, n = controller.getParameterCount(); i < n; ++i) {
        Vst::ParameterInfo info {};
        if (controller.getParameterInfo(i, info) != kResultTrue)
            continue;
        const std::string title = VST3::StringConvert::convert(info.title);
        for (const std::string& end : { "(CC " + cc + ")", "Controller " + cc }) {
            if (title.size() >= end.size() && title.compare(title.size() - end.size(), end.size(), end) == 0)
                return info.flags;
        }
    }
    return -1;
}

// The controllers which the instrument does not use are hidden, and its key
// switches are named. Return what is wrong, if anything.
static const char* checkInstrumentInfo(const VST3::Hosting::PluginFactory& factory, const FUID& cid, std::string session)
{
    Vst::HostApplication host;
    ComponentHandler handler;
    TUID tuid;
    cid.toTUID(tuid);
    auto component = factory.createInstance<Vst::IComponent>(VST3::UID::fromTUID(tuid));
    if (!component || component->initialize(&host) != kResultOk)
        return "cannot create the plugin";
    struct Terminate {
        Vst::IComponent& component;
        ~Terminate()
        {
            component.setActive(false);
            component.terminate();
        }
    } terminate { *component };

    FUnknownPtr<Vst::IEditController> controller(component);
    FUnknownPtr<Vst::IKeyswitchController> keyswitches(component);
    if (!controller || !keyswitches)
        return "an interface is missing";
    controller->setComponentHandler(&handler);

    constexpr int32 kFlags = Vst::ParameterInfo::kIsHidden | Vst::ParameterInfo::kCanAutomate | Vst::ParameterInfo::kIsReadOnly;
    constexpr int32 kHidden = Vst::ParameterInfo::kIsHidden | Vst::ParameterInfo::kIsReadOnly;
    const auto isShown = [&](const char* cc) { return (controllerFlags(*controller, cc) & kFlags) == Vst::ParameterInfo::kCanAutomate; };
    const auto isHidden = [&](const char* cc) { return (controllerFlags(*controller, cc) & kFlags) == kHidden; };
    const auto load = [&](const std::string& state) {
        handler.restarts = 0;
        MemoryStream input(const_cast<char*>(state.data()), TSize(state.size()));
        return component->setState(&input) == kResultOk
            && waitForInstrument(handler);
    };

    if (!isShown("20") || !isShown("22"))
        return "a controller is hidden before loading an instrument";
    if (keyswitches->getKeyswitchCount(0, 0) != 0)
        return "there are key switches before loading an instrument";

    const std::string name = "session.sfz";
    const size_t position = session.find(name);
    if (position == std::string::npos)
        return "the session has no instrument";
    std::string other = session;
    other.replace(position, name.size(), "strings.sfz");

    if (!activate(*component))
        return "cannot activate the plugin";
    if (!load(session))
        return "the host is not told about the instrument";
    // The session has a value for CC 300, which may be automated
    if (!isShown("20") || !isHidden("22") || !isShown("300") || !isHidden("301"))
        return "the wrong controllers are hidden";
    if (keyswitches->getKeyswitchCount(0, 0) != 0)
        return "key switches without a name are listed";

    if (!load(other))
        return "the host is not told about the next instrument";
    if (!isShown("22"))
        return "a controller is still hidden with the next instrument";
    Vst::KeyswitchInfo info {};
    if (keyswitches->getKeyswitchCount(0, 0) != 2 // and not the other key which has a name
        || keyswitches->getKeyswitchInfo(0, 0, 1, info) != kResultOk
        || VST3::StringConvert::convert(info.title) != "Staccato"
        || info.keyswitchMin != 25 || info.keyswitchMax != 25
        || keyswitches->getKeyswitchInfo(0, 0, 2, info) == kResultOk)
        return "the key switches are wrong";
    for (const auto& [bus, channel] : { std::pair<int32, int16> { 1, 0 }, { -1, 0 }, { 0, -1 }, { 0, 16 } }) {
        if (keyswitches->getKeyswitchCount(bus, channel) != 0 || keyswitches->getKeyswitchInfo(bus, channel, 0, info) == kResultOk)
            return "there are key switches in a bus or a channel which does not exist";
    }
    return nullptr;
}

// VST3 has no MIDI events for the controllers and the program changes: the host
// changes parameters which the plugin gives for them. Return what is wrong, if anything.
static const char* checkMidi(const VST3::Hosting::PluginFactory& factory, const FUID& cid, std::string session)
{
    Vst::HostApplication host;
    ComponentHandler handler;
    TUID tuid;
    cid.toTUID(tuid);
    auto component = factory.createInstance<Vst::IComponent>(VST3::UID::fromTUID(tuid));
    if (!component || component->initialize(&host) != kResultOk)
        return "cannot create the plugin";
    struct Terminate {
        Vst::IComponent& component;
        ~Terminate()
        {
            component.setActive(false);
            component.terminate();
        }
    } terminate { *component };

    FUnknownPtr<Vst::IEditController> controller(component);
    FUnknownPtr<Vst::IAudioProcessor> processor(component);
    FUnknownPtr<Vst::IMidiMapping> mapping(component);
    FUnknownPtr<Vst::IUnitInfo> units(component);
    if (!controller || !processor || !mapping || !units)
        return "an interface is missing";

    const std::string name = "session.sfz";
    const size_t position = session.find(name);
    if (position == std::string::npos)
        return "the session has no instrument";
    session.replace(position, name.size(), "program.sfz");
    MemoryStream input(session.data(), TSize(session.size()));
    controller->setComponentHandler(&handler);
    if (component->setState(&input) != kResultOk)
        return "the session was rejected";

    component->activateBus(Vst::kEvent, Vst::kInput, 0, true);
    component->activateBus(Vst::kAudio, Vst::kOutput, 0, true);
    if (!activate(*component))
        return "cannot activate the plugin";
    if (!waitForInstrument(handler))
        return "the host is not told about the instrument";
    processor->setProcessing(true);

    Vst::HostProcessData data;
    data.prepare(*component, kFrames, Vst::kSample32);
    // Peak of a block, at the beginning of which a parameter changes or the key 60 is pressed
    const auto process = [&](Vst::ParamID parameter, Vst::ParamValue value, bool note) {
        Vst::ParameterChanges changes, outputChanges;
        Vst::EventList events, outputEvents;
        if (parameter != Vst::kNoParamId) {
            int32 index = 0;
            changes.addParameterData(parameter, index)->addPoint(0, value, index);
        }
        if (note) {
            Vst::Event event {};
            event.type = Vst::Event::kNoteOnEvent;
            event.noteOn = { 0, 60, 0.0f, 1.0f, 0, -1 };
            events.addEvent(event);
        }
        data.numSamples = kFrames;
        data.inputParameterChanges = &changes;
        data.outputParameterChanges = &outputChanges;
        data.inputEvents = &events;
        data.outputEvents = &outputEvents;
        processor->process(data);
        float peak = 0.0f;
        for (int32 i = 0; i < kFrames; ++i)
            peak = std::max(peak, std::fabs(data.outputs[0].channelBuffers32[0][i]));
        return peak;
    };
    // The controllers are smoothed
    const auto settle = [&] {
        for (int i = 0; i < 20; ++i)
            process(Vst::kNoParamId, 0.0, false);
        return process(Vst::kNoParamId, 0.0, false);
    };

    Vst::ParamID cc20 = Vst::kNoParamId;
    if (mapping->getMidiControllerAssignment(0, 0, 20, cc20) != kResultTrue)
        return "a MIDI controller has no parameter";
    Vst::ParamID program = Vst::kNoParamId;
    Vst::UnitID channelUnit = -1;
    if (units->getUnitByBus(Vst::kEvent, Vst::kInput, 0, 0, channelUnit) != kResultTrue)
        return "the first MIDI channel has no unit";
    for (int32 i = 0, n = controller->getParameterCount(); i < n; ++i) {
        Vst::ParameterInfo info {};
        if (controller->getParameterInfo(i, info) == kResultTrue && info.unitId == channelUnit
            && (info.flags & Vst::ParameterInfo::kIsProgramChange))
            program = info.id;
    }
    if (program == Vst::kNoParamId)
        return "the program change has no parameter";

    process(cc20, 1.0, false);
    process(Vst::kNoParamId, 0.0, true);
    if (settle() != 0.0f)
        return "a region of another program sounds";
    process(program, 5.0 / 127.0, false);
    process(Vst::kNoParamId, 0.0, true);
    const float open = settle();
    if (open < 0.05f)
        return "the program change has no effect";
    for (const double value : { 0.0, 1.0, 0.25, 0.0 }) {
        process(cc20, value, false);
        const float expected = open * static_cast<float>(std::round(value * 127.0) / 127.0);
        if (std::fabs(settle() - expected) > 0.05f * open)
            return "a MIDI controller is not followed";
    }
    processor->setProcessing(false);
    return nullptr;
}

int main(int argc, char* argv[])
{
    const bool update = argc == 4 && std::string(argv[3]) == "--update";
    if (argc != 3 && !update) {
        std::fprintf(stderr, "Usage: %s <sfizz.vst3> <sessions directory> [--update]\n", argv[0]);
        return 1;
    }

    std::string error;
    auto module = VST3::Hosting::Module::create(argv[1], error);
    if (!module) {
        std::fprintf(stderr, "Cannot load %s: %s\n", argv[1], error.c_str());
        return 1;
    }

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
        const fs::path parametersFile = fs::path(session).replace_extension(".params");
        const fs::path savedFile = fs::path(session).replace_extension(".resaved");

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

    for (const auto& plugin : kPlugins) {
        const char* problem = checkInstrumentInfo(module->getFactory(), plugin.cid, readFile("vst3/version5.vststate"));
        std::printf("%s: controllers and key switches in %s\n", problem ? "FAIL" : "ok", plugin.name);
        if (problem) {
            ++failures;
            std::printf("  %s\n", problem);
        }

        problem = checkMidi(module->getFactory(), plugin.cid, readFile("vst3/version5.vststate"));
        std::printf("%s: MIDI controllers and program changes in %s\n", problem ? "FAIL" : "ok", plugin.name);
        if (problem) {
            ++failures;
            std::printf("  %s\n", problem);
        }
    }

    return failures ? 1 : 0;
}
