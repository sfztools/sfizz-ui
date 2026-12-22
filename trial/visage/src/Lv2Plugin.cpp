// SPDX-License-Identifier: BSD-2-Clause
#include "Lv2Ports.h"
#include "TrialSynth.h"
#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/core/lv2_util.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/urid/urid.h>
#include <cmath>
#include <limits>
#include <memory>

namespace {

using namespace trial;

struct Plugin {
    TrialSynth synth;
    double sampleRate = 48000.0;
    int maxBlock = 0;
    LV2_URID midiEvent = 0;
    void* ports[kNumPorts] {};
    float params[kNumParams];
    float levels[2] {};

    float* output(int port) const { return static_cast<float*>(ports[port]); }
};

LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const* features)
{
    LV2_URID_Map* map = nullptr;
    const LV2_Options_Option* options = nullptr;
    if (lv2_features_query(features, LV2_URID__map, &map, true, LV2_OPTIONS__options, &options, false, nullptr))
        return nullptr;

    auto plugin = std::make_unique<Plugin>();
    plugin->sampleRate = rate;
    plugin->midiEvent = map->map(map->handle, LV2_MIDI__MidiEvent);
    std::fill(std::begin(plugin->params), std::end(plugin->params), std::numeric_limits<float>::quiet_NaN());

    plugin->maxBlock = 8192;
    const LV2_URID maxBlock = map->map(map->handle, LV2_BUF_SIZE__maxBlockLength);
    const LV2_URID intType = map->map(map->handle, LV2_ATOM__Int);
    for (const LV2_Options_Option* o = options; o && o->key; ++o) {
        if (o->key == maxBlock && o->type == intType)
            plugin->maxBlock = *static_cast<const int32_t*>(o->value);
    }
    plugin->synth.prepare(rate, plugin->maxBlock);
    return plugin.release();
}

void connectPort(LV2_Handle handle, uint32_t port, void* data)
{
    if (port < kNumPorts)
        static_cast<Plugin*>(handle)->ports[port] = data;
}

void run(LV2_Handle handle, uint32_t frameCount)
{
    auto& plugin = *static_cast<Plugin*>(handle);
    for (int i = 0; i < kNumParams; ++i) {
        const float value = *plugin.output(kPortFirstParam + i);
        if (value != plugin.params[i]) {
            plugin.params[i] = value;
            plugin.synth.setParam(0, i, value);
        }
    }

    const auto* events = static_cast<const LV2_Atom_Sequence*>(plugin.ports[kPortEvents]);
    LV2_ATOM_SEQUENCE_FOREACH(events, event)
    {
        if (event->body.type != plugin.midiEvent || event->body.size < 3)
            continue;
        const auto* message = reinterpret_cast<const uint8_t*>(event + 1);
        const int delay = static_cast<int>(event->time.frames);
        const auto type = lv2_midi_message_type(message);
        if (type == LV2_MIDI_MSG_NOTE_ON)
            plugin.synth.note(delay, message[1], message[2] / 127.0f);
        else if (type == LV2_MIDI_MSG_NOTE_OFF)
            plugin.synth.note(delay, message[1], 0.0f);
    }

    float* left = plugin.output(kPortLeft);
    float* right = plugin.output(kPortRight);
    const int frames = static_cast<int>(frameCount);
    for (int done = 0; done < frames;) {
        const int block = std::min(frames - done, plugin.maxBlock);
        plugin.synth.render(left + done, right + done, block);
        done += block;
    }

    plugin.levels[0] = TrialSynth::follow(plugin.levels[0], left, frames, plugin.sampleRate);
    plugin.levels[1] = TrialSynth::follow(plugin.levels[1], right, frames, plugin.sampleRate);
    *plugin.output(kPortVoices) = static_cast<float>(plugin.synth.voices());
    *plugin.output(kPortLevelLeft) = plugin.levels[0];
    *plugin.output(kPortLevelRight) = plugin.levels[1];
}

void deactivate(LV2_Handle handle) { static_cast<Plugin*>(handle)->synth.allSoundOff(); }
void cleanup(LV2_Handle handle) { delete static_cast<Plugin*>(handle); }

const LV2_Descriptor kDescriptor = { TRIAL_URI, instantiate, connectPort, nullptr, run, deactivate, cleanup, nullptr };

} // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index)
{
    return index == 0 ? &kDescriptor : nullptr;
}
