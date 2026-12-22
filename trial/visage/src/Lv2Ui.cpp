// SPDX-License-Identifier: BSD-2-Clause
#include "Editor.h"
#include "Lv2Ports.h"
#include <lv2/atom/atom.h>
#include <lv2/core/lv2_util.h>
#include <lv2/midi/midi.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

using namespace trial;

class Lv2Ui final : private EditorHost {
public:
    Lv2Ui(LV2UI_Write_Function write, LV2UI_Controller controller, LV2_URID_Map* map, LV2UI_Touch* touch, LV2UI_Resize* resize)
        : write_(write), controller_(controller), touch_(touch), resize_(resize)
    {
        eventTransfer_ = map->map(map->handle, LV2_ATOM__eventTransfer);
        midiEvent_ = map->map(map->handle, LV2_MIDI__MidiEvent);
        for (int i = 0; i < kNumParams; ++i)
            values_[i] = kParams[i].def;
        editor_ = std::make_unique<Editor>(static_cast<EditorHost&>(*this));
        editor_->onResizeRequest = [this] { requestSize(); };
    }

    bool attach(void* parent)
    {
        requestSize();
        return editor_->attach(parent);
    }

    void portEvent(uint32_t port, uint32_t size, uint32_t format, const void* data)
    {
        if (format != 0 || size != sizeof(float))
            return;
        const float value = *static_cast<const float*>(data);
        if (port >= kPortFirstParam && port < kPortFirstParam + kNumParams)
            values_[port - kPortFirstParam] = value;
        else if (port == kPortVoices)
            voices_ = static_cast<int>(value);
        else if (port == kPortLevelLeft || port == kPortLevelRight)
            levels_[port - kPortLevelLeft] = value;
    }

    Editor& editor() { return *editor_; }

private:
    float param(int index) override { return values_[index]; }
    void beginEdit(int index) override { grab(index, true); }
    void endEdit(int index) override { grab(index, false); }
    void setParam(int index, float value) override
    {
        if (index == kInstrument)
            value = std::round(value);
        values_[index] = value;
        write_(controller_, kPortFirstParam + index, sizeof(float), 0, &value);
    }
    void note(int key, float velocity) override
    {
        struct {
            LV2_Atom atom;
            uint8_t data[3];
        } message {};
        message.atom = { 3, midiEvent_ };
        message.data[0] = velocity > 0.0f ? LV2_MIDI_MSG_NOTE_ON : LV2_MIDI_MSG_NOTE_OFF;
        message.data[1] = static_cast<uint8_t>(key);
        message.data[2] = velocity > 0.0f ? static_cast<uint8_t>(std::clamp(velocity * 127.0f, 1.0f, 127.0f)) : 0;
        write_(controller_, kPortEvents, sizeof(LV2_Atom) + 3, eventTransfer_, &message);
    }
    int voices() override { return voices_; }
    float level(int channel) override { return levels_[channel]; }

    void grab(int index, bool grabbed)
    {
        if (touch_)
            touch_->touch(touch_->handle, kPortFirstParam + index, grabbed);
    }

    void requestSize()
    {
        if (resize_)
            resize_->ui_resize(resize_->handle, static_cast<int>(editor_->width()), static_cast<int>(editor_->height()));
    }

    LV2UI_Write_Function write_;
    LV2UI_Controller controller_;
    LV2UI_Touch* touch_;
    LV2UI_Resize* resize_;
    LV2_URID eventTransfer_;
    LV2_URID midiEvent_;
    float values_[kNumParams];
    int voices_ = 0;
    float levels_[2] {};
    std::unique_ptr<Editor> editor_;
};

LV2UI_Handle instantiate(const LV2UI_Descriptor*, const char*, const char*, LV2UI_Write_Function write,
    LV2UI_Controller controller, LV2UI_Widget* widget, const LV2_Feature* const* features)
{
    LV2_URID_Map* map = nullptr;
    void* parent = nullptr;
    LV2UI_Touch* touch = nullptr;
    LV2UI_Resize* resize = nullptr;
    if (lv2_features_query(features, LV2_URID__map, &map, true, LV2_UI__parent, &parent, true, LV2_UI__touch, &touch, false,
            LV2_UI__resize, &resize, false, nullptr))
        return nullptr;

    // Without a UI, the host shows its own controls
    if (!Editor::supported())
        return nullptr;

    auto ui = std::make_unique<Lv2Ui>(write, controller, map, touch, resize);
    if (!ui->attach(parent))
        return nullptr;
    *widget = ui->editor().nativeWindow();
    return ui.release();
}

void cleanup(LV2UI_Handle handle) { delete static_cast<Lv2Ui*>(handle); }

void portEvent(LV2UI_Handle handle, uint32_t port, uint32_t size, uint32_t format, const void* data)
{
    static_cast<Lv2Ui*>(handle)->portEvent(port, size, format, data);
}

int idle(LV2UI_Handle handle)
{
    static_cast<Lv2Ui*>(handle)->editor().processEvents();
    return 0;
}

int resize(LV2UI_Feature_Handle handle, int width, int height)
{
    if (width <= 0 || height <= 0)
        return 1;
    static_cast<Lv2Ui*>(handle)->editor().setSize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    return 0;
}

const void* extensionData(const char* uri)
{
    static const LV2UI_Idle_Interface idleInterface = { idle };
    static const LV2UI_Resize resizeInterface = { nullptr, resize };
    if (!std::strcmp(uri, LV2_UI__idleInterface))
        return &idleInterface;
    if (!std::strcmp(uri, LV2_UI__resize))
        return &resizeInterface;
    return nullptr;
}

const LV2UI_Descriptor kDescriptor = { TRIAL_URI "#ui", instantiate, cleanup, portEvent, extensionData };

} // namespace

LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor(uint32_t index)
{
    return index == 0 ? &kDescriptor : nullptr;
}
