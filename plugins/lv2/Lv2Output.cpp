// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Events of the LV2 plugin to the host and to its UI

#include "Lv2Plugin.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace sfizz2 {

namespace {

    constexpr float kLevelsPeriod = 1.0f / 30; // seconds between updates of the UI, at least

    // Writes an event entirely, or not at all if it does not fit in the buffer.
    template <class F>
    bool writeEvent(LV2_Atom_Forge& forge, F&& write)
    {
        if (!forge.buf || !forge.stack)
            return false;

        const uint32_t start = forge.offset;
        LV2_Atom_Forge_Frame* const parent = forge.stack;
        // Events are padded to 8 bytes. The forge does not tell if this did not fit.
        if (lv2_atom_forge_frame_time(&forge, 0) && write() && forge.offset % 8 == 0)
            return true;

        // The sequence has grown by what was written
        lv2_atom_forge_deref(&forge, parent->ref)->size -= forge.offset - start;
        forge.stack = parent;
        forge.offset = start;
        return false;
    }

    template <class F>
    bool writeObject(LV2_Atom_Forge& forge, LV2_URID type, F&& writeProperties)
    {
        return writeEvent(forge, [&] {
            LV2_Atom_Forge_Frame frame;
            if (!lv2_atom_forge_object(&forge, &frame, 0, type))
                return false;
            const bool ok = writeProperties();
            lv2_atom_forge_pop(&forge, &frame);
            return ok;
        });
    }

    template <class F>
    bool writeProperty(LV2_Atom_Forge& forge, const Uris& uris, LV2_URID property, F&& writeValue)
    {
        return writeObject(forge, uris.patchSet, [&] {
            return lv2_atom_forge_key(&forge, uris.patchProperty)
                && lv2_atom_forge_urid(&forge, property)
                && lv2_atom_forge_key(&forge, uris.patchValue)
                && writeValue();
        });
    }

} // namespace

bool Lv2Plugin::writeController(int cc)
{
    const float value = core_->controllerValue(cc);
    if (cc >= kFirstControllerProperty)
        return writeProperty(forge_, uris_, properties_.controllers[cc], [&] { return lv2_atom_forge_float(&forge_, value) != 0; });

    // Hosts don't know the others as properties. Ardour prints a warning for
    // each of them from its audio thread.
    if (!core_->uiActive())
        return true;
    const ControllerValue data { cc, value };
    return writeEvent(forge_, [&] {
        return lv2_atom_forge_atom(&forge_, sizeof(data), uris_.controllerValue)
            && lv2_atom_forge_write(&forge_, &data, sizeof(data));
    });
}

// What can't be written is kept for the next cycle.
void Lv2Plugin::writeChanges()
{
    for (uint32_t k = 0; k < kNumFiles; ++k) {
        if (core_->takeFileChanged(kAllFiles[k]))
            sendFile_[k] = true;
        if (!sendFile_[k])
            continue;
        if (!properties_.files[k]) {
            sendFile_[k] = false;
            continue;
        }
        bool written = false;
        core_->tryWithPath(kAllFiles[k], [&](const char* path) {
            written = writeProperty(forge_, uris_, properties_.files[k], [&] {
                return lv2_atom_forge_path(&forge_, path, static_cast<uint32_t>(std::strlen(path)));
            });
        });
        if (written)
            sendFile_[k] = false;
    }

    if (core_->takeStateChanged())
        sendStateChanged_ = true;
    if (sendStateChanged_ && writeObject(forge_, uris_.stateChanged, [] { return true; }))
        sendStateChanged_ = false;

    if (core_->takeDescriptionChanged()) {
        midnamChanged_ = true;
        sendDescription_ = true;
        restartDescription();
    }
    if (sendDescription_) {
        char text[1024];
        const Core::Counts& counts = core_->counts();
        const int size = std::snprintf(text, sizeof(text), "%d regions, %d groups, %d samples",
            counts.regions.load(), counts.groups.load(), counts.samples.load());
        if (writeProperty(forge_, uris_, properties_.description, [&] {
                return lv2_atom_forge_string(&forge_, text, static_cast<uint32_t>(size)) != 0;
            }))
            sendDescription_ = false;
    }

    while (sendController_ >= 0 || (sendController_ = core_->takeControllerChanged()) >= 0) {
        if (!writeController(sendController_))
            break;
        sendController_ = -1;
    }
}

void Lv2Plugin::writeUiStatus(uint32_t frames)
{
    writeDescriptionPart();

    const std::array<uint64_t, 2> keysDown = core_->keysDown();
    if (keysDown != sentKeysDown_ && writeEvent(forge_, [&] {
            return lv2_atom_forge_atom(&forge_, sizeof(keysDown), uris_.keysDown)
                && lv2_atom_forge_write(&forge_, keysDown.data(), sizeof(keysDown));
        }))
        sentKeysDown_ = keysDown;

    const uint32_t filesFailed = core_->failedFiles();
    if (filesFailed != sentFilesFailed_ && writeEvent(forge_, [&] {
            return lv2_atom_forge_atom(&forge_, sizeof(filesFailed), uris_.filesFailed)
                && lv2_atom_forge_write(&forge_, &filesFailed, sizeof(filesFailed));
        }))
        sentFilesFailed_ = filesFailed;

    framesSinceLevels_ += std::min(frames, 1u << 30);
    if (framesSinceLevels_ < kLevelsPeriod * core_->sampleRate())
        return;
    framesSinceLevels_ = 0;
    float levels[2 * kMaxChannels];
    core_->levels(levels);
    core_->takePeaks(levels + variant_.channels);
    writeEvent(forge_, [&] {
        // `lv2_atom_forge_vector` does not tell when the values don't fit
        const LV2_Atom_Vector_Body vector { sizeof(float), uris_.atomFloat };
        const uint32_t size = 2 * static_cast<uint32_t>(variant_.channels) * sizeof(float);
        return lv2_atom_forge_atom(&forge_, sizeof(vector) + size, uris_.audioLevels)
            && lv2_atom_forge_raw(&forge_, &vector, sizeof(vector))
            && lv2_atom_forge_write(&forge_, levels, size);
    });
}

// The description can be larger than the buffers of the host, so it is sent
// over several cycles.
void Lv2Plugin::writeDescriptionPart()
{
    if (!sendDescriptionParts_)
        return;

    uint8_t data[4096];
    DescriptionPart part = nextPart_;
    const uint32_t overhead = sizeof(LV2_Atom_Event) + sizeof(part);
    const uint32_t available = (forge_.size - forge_.offset) & ~7u; // with the padding
    if (available <= overhead)
        return;
    const uint32_t size = core_->readDescriptionBlob(
        part.offset, data, std::min<uint32_t>(sizeof(data), available - overhead), part.serial, part.total);
    if (size == 0)
        return;
    if (part.offset > 0 && part.serial != nextPart_.serial) { // changed meanwhile
        nextPart_ = {};
        return;
    }
    if (!writeEvent(forge_, [&] {
            if (!lv2_atom_forge_atom(&forge_, sizeof(part) + size, uris_.descriptionPart)
                || !lv2_atom_forge_raw(&forge_, &part, sizeof(part))
                || !lv2_atom_forge_raw(&forge_, data, size))
                return false;
            lv2_atom_forge_pad(&forge_, sizeof(part) + size);
            return true;
        }))
        return;
    nextPart_ = part;
    nextPart_.offset += size;
    sendDescriptionParts_ = nextPart_.offset < part.total;
}

void Lv2Plugin::sendMessage(const void* data, uint32_t size)
{
    writeEvent(forge_, [&] {
        if (!lv2_atom_forge_atom(&forge_, size, uris_.oscBlob) || !lv2_atom_forge_raw(&forge_, data, size))
            return false;
        lv2_atom_forge_pad(&forge_, size);
        return true;
    });
}

} // namespace sfizz2
