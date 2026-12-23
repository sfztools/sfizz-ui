// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../core/InstrumentDescription.h"
#include "../ui/Editor.h"
#include "Lv2Ids.h"
#include "Ports.h"
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/core/lv2_util.h>
#include <lv2/midi/midi.h>
#include <lv2/patch/patch.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <sfizz_message.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>

namespace sfizz2 {
namespace {

    using Clock = std::chrono::steady_clock;

    constexpr uint32_t kEventsIn = 0; // index of the port, in all the plugins
    constexpr auto kPollPeriod = std::chrono::seconds(1);

    class Ui final : private EditorHost {
    public:
        struct Features {
            LV2_URID_Map* map = nullptr;
            LV2UI_Touch* touch = nullptr;
            LV2UI_Resize* resize = nullptr;
            void* parent = nullptr;
        };

        Ui(const Variant& variant, const Features& features, LV2UI_Write_Function write, LV2UI_Controller controller);
        ~Ui() { sendUiActive(false); }

        bool attach();
        void* window() const { return editor_->nativeWindow(); }
        void setSize(uint32_t width, uint32_t height) { editor_->setSize(width, height); }
        void portEvent(uint32_t port, uint32_t size, uint32_t format, const void* data);
        void idle();

    private:
        // Host of the UI
        const char* formatName() const override { return "LV2 plugin"; }
        bool hasControl(Control control) const override { return portOf(control) >= 0; }
        bool acceptsValue(Control control, float value) const override;
        float value(ParamId param) override;
        void beginEdit(ParamId param) override { touch(param, true); }
        void setValue(ParamId param, float value) override;
        void endEdit(ParamId param) override { touch(param, false); }
        bool hasFile(FileKind kind) const override { return properties_.files[enumIndex(kind)] != 0; }
        std::string file(FileKind kind) override { return files_[enumIndex(kind)]; }
        void setFile(FileKind kind, const std::string& path) override;
        bool fileFailed(FileKind kind) override { return (filesFailed_ >> enumIndex(kind)) & 1; }
        std::shared_ptr<const InstrumentDescription> description() override { return description_; }
        void note(int key, float velocity) override;
        bool keyDown(int key) override { return (keysDown_[static_cast<size_t>(key / 64)] >> (key % 64)) & 1; }
        int keyswitch() override { return keyswitch_; }
        int voices() override { return voices_; }
        size_t memory() override { return memory_; }
        int channels() const override { return variant_.channels; }
        void levels(float* levels) override { std::copy_n(levels_, variant_.channels, levels); }
        void takePeaks(float* peaks) override
        {
            std::copy_n(peaks_, variant_.channels, peaks);
            std::fill_n(peaks_, variant_.channels, 0.0f);
        }

        // To the plugin
        int portOf(Control control) const { return portOfControl_[enumIndex(control)]; }
        void touch(ParamId param, bool grabbed);
        template <class F>
        void sendObject(LV2_URID type, F&& writeProperties);
        template <class F>
        void sendProperty(LV2_URID property, F&& writeValue);
        void sendUiActive(bool active);
        void sendGet(LV2_URID property = 0);
        void sendQuery(const char* path);

        // From the plugin
        void receive(const LV2_Atom& atom);
        void receiveProperty(const LV2_Atom_Object& object);
        void receiveMessage(const void* data, uint32_t size);
        void receiveDescription(const void* data, uint32_t size);

        const Variant& variant_;
        const Features features_;
        const LV2UI_Write_Function write_;
        const LV2UI_Controller controller_;
        const Properties properties_;
        std::unordered_map<LV2_URID, int> controllerOfProperty_;
        LV2_Atom_Forge forge_;
        struct {
            LV2_URID eventTransfer, midiEvent, patchGet, patchSet, patchProperty, patchValue;
            LV2_URID uiActive, oscBlob, audioLevels, keysDown, filesFailed, controllerValue, descriptionPart;
        } uris_;
        int portOfControl_[kNumControls];

        float controls_[kNumControls];
        float controllers_[kNumCCs] {};
        std::string files_[kNumFiles];
        uint32_t filesFailed_ = 0;
        std::shared_ptr<const InstrumentDescription> description_ = std::make_shared<InstrumentDescription>();
        std::string descriptionBlob_; // the parts received
        uint32_t descriptionSerial_ = 0;
        bool descriptionComplete_ = false;
        bool descriptionProgress_ = false; // since the last poll
        std::array<uint64_t, 2> keysDown_ {};
        int keyswitch_ = -1;
        int voices_ = 0;
        size_t memory_ = 0;
        float levels_[kMaxChannels] {};
        float peaks_[kMaxChannels] {}; // since the last time the UI took them
        Clock::time_point nextPoll_ {};

        EditorState editorState_;
        std::unique_ptr<Editor> editor_; // the last one, since it uses everything
    };

    Ui::Ui(const Variant& variant, const Features& features, LV2UI_Write_Function write, LV2UI_Controller controller)
        : variant_(variant)
        , features_(features)
        , write_(write)
        , controller_(controller)
        , properties_(features.map, variant.sfizz1)
    {
        const auto map = [&](const char* uri) { return features.map->map(features.map->handle, uri); };
        uris_.eventTransfer = map(LV2_ATOM__eventTransfer);
        uris_.midiEvent = map(LV2_MIDI__MidiEvent);
        uris_.patchGet = map(LV2_PATCH__Get);
        uris_.patchSet = map(LV2_PATCH__Set);
        uris_.patchProperty = map(LV2_PATCH__property);
        uris_.patchValue = map(LV2_PATCH__value);
        uris_.uiActive = map(SFIZZ2__uiActive);
        uris_.oscBlob = map(SFIZZ2__OSCBlob);
        uris_.audioLevels = map(SFIZZ2__AudioLevels);
        uris_.keysDown = map(SFIZZ2__KeysDown);
        uris_.filesFailed = map(SFIZZ2__FilesFailed);
        uris_.controllerValue = map(SFIZZ2__ControllerValue);
        uris_.descriptionPart = map(SFIZZ2__DescriptionPart);
        lv2_atom_forge_init(&forge_, features.map);

        for (int cc = 0; cc < kNumCCs; ++cc)
            controllerOfProperty_[properties_.controllers[cc]] = cc;
        std::fill(std::begin(portOfControl_), std::end(portOfControl_), -1);
        for (size_t i = 0; i < variant.ports.size(); ++i) {
            if (variant.ports[i].role == Port::ControlIn)
                portOfControl_[enumIndex(variant.ports[i].control)] = static_cast<int>(i);
        }
        for (uint32_t i = 0; i < kNumControls; ++i)
            controls_[i] = controlSpec(static_cast<Control>(i)).fallback;

        editor_ = std::make_unique<Editor>(static_cast<EditorHost&>(*this), editorState_);
        editor_->onResizeRequest = [this] {
            return !features_.resize
                || features_.resize->ui_resize(features_.resize->handle, static_cast<int>(editor_->width()), static_cast<int>(editor_->height())) == 0;
        };
    }

    bool Ui::attach()
    {
        editor_->onResizeRequest();
        if (!editor_->attach(features_.parent))
            return false;
        sendUiActive(true);
        sendGet();
        return true;
    }

    void Ui::idle()
    {
        editor_->processEvents();

        const auto now = Clock::now();
        if (now < nextPoll_)
            return;
        nextPoll_ = now + kPollPeriod;
        sendQuery("/mem/buffers");
        // Some parts are lost when the buffers of the host are full
        if (!descriptionComplete_ && !descriptionProgress_)
            sendGet(properties_.description);
        descriptionProgress_ = false;
    }

    // --- To the plugin

    bool Ui::acceptsValue(Control control, float value) const
    {
        const int port = portOf(control);
        if (port < 0)
            return false;
        const Port& info = variant_.ports[static_cast<size_t>(port)];
        return info.decode(info.encode(value)) == value;
    }

    float Ui::value(ParamId param)
    {
        return isController(param) ? controllers_[controllerOf(param)] : controls_[param];
    }

    void Ui::setValue(ParamId param, float value)
    {
        if (isController(param)) {
            controllers_[controllerOf(param)] = value;
            sendProperty(properties_.controllers[static_cast<size_t>(controllerOf(param))],
                [&] { lv2_atom_forge_float(&forge_, value); });
            return;
        }
        const int port = portOf(static_cast<Control>(param));
        if (port < 0)
            return;
        controls_[param] = value;
        const float encoded = variant_.ports[static_cast<size_t>(port)].encode(value);
        write_(controller_, static_cast<uint32_t>(port), sizeof(encoded), 0, &encoded);
    }

    void Ui::touch(ParamId param, bool grabbed)
    {
        const int port = isController(param) ? -1 : portOf(static_cast<Control>(param));
        if (features_.touch && port >= 0)
            features_.touch->touch(features_.touch->handle, static_cast<uint32_t>(port), grabbed);
    }

    void Ui::setFile(FileKind kind, const std::string& path)
    {
        const LV2_URID property = properties_.files[enumIndex(kind)];
        if (!property || path.size() >= kMaxPathSize)
            return;
        files_[enumIndex(kind)] = path;
        sendProperty(property, [&] { lv2_atom_forge_path(&forge_, path.c_str(), static_cast<uint32_t>(path.size())); });
    }

    void Ui::note(int key, float velocity)
    {
        struct {
            LV2_Atom atom;
            uint8_t data[3];
        } message {};
        const bool on = velocity > 0.0f;
        message.atom = { sizeof(message.data), uris_.midiEvent };
        message.data[0] = on ? LV2_MIDI_MSG_NOTE_ON : LV2_MIDI_MSG_NOTE_OFF;
        message.data[1] = static_cast<uint8_t>(key);
        message.data[2] = on ? static_cast<uint8_t>(std::clamp(velocity * 127.0f, 1.0f, 127.0f)) : 0;
        write_(controller_, kEventsIn, sizeof(LV2_Atom) + sizeof(message.data), uris_.eventTransfer, &message);
    }

    template <class F>
    void Ui::sendObject(LV2_URID type, F&& writeProperties)
    {
        alignas(LV2_Atom) uint8_t buffer[kMaxPathSize + 256];
        LV2_Atom_Forge_Frame frame;
        lv2_atom_forge_set_buffer(&forge_, buffer, sizeof(buffer));
        lv2_atom_forge_object(&forge_, &frame, 0, type);
        writeProperties();
        lv2_atom_forge_pop(&forge_, &frame);
        const auto* atom = reinterpret_cast<const LV2_Atom*>(buffer);
        write_(controller_, kEventsIn, lv2_atom_total_size(atom), uris_.eventTransfer, atom);
    }

    template <class F>
    void Ui::sendProperty(LV2_URID property, F&& writeValue)
    {
        sendObject(uris_.patchSet, [&] {
            lv2_atom_forge_key(&forge_, uris_.patchProperty);
            lv2_atom_forge_urid(&forge_, property);
            lv2_atom_forge_key(&forge_, uris_.patchValue);
            writeValue();
        });
    }

    void Ui::sendUiActive(bool active)
    {
        sendProperty(uris_.uiActive, [&] { lv2_atom_forge_bool(&forge_, active); });
        if (active)
            sendQuery("/sw/last/current");
    }

    // Ask for a property, or for all of them
    void Ui::sendGet(LV2_URID property)
    {
        sendObject(uris_.patchGet, [&] {
            if (property) {
                lv2_atom_forge_key(&forge_, uris_.patchProperty);
                lv2_atom_forge_urid(&forge_, property);
            }
        });
    }

    void Ui::sendQuery(const char* path)
    {
        alignas(LV2_Atom) uint8_t buffer[256];
        const uint32_t size = sfizz_prepare_message(buffer + sizeof(LV2_Atom), sizeof(buffer) - sizeof(LV2_Atom), path, "", nullptr);
        if (size > sizeof(buffer) - sizeof(LV2_Atom))
            return;
        const LV2_Atom header { size, uris_.oscBlob };
        std::memcpy(buffer, &header, sizeof(header));
        write_(controller_, kEventsIn, static_cast<uint32_t>(sizeof(header)) + size, uris_.eventTransfer, buffer);
    }

    // --- From the plugin

    void Ui::portEvent(uint32_t port, uint32_t size, uint32_t format, const void* data)
    {
        if (port >= variant_.ports.size())
            return;
        const Port& info = variant_.ports[port];
        if (format == 0 && size == sizeof(float)) {
            const float value = *static_cast<const float*>(data);
            if (!std::isfinite(value))
                return;
            if (info.role == Port::ControlIn)
                controls_[static_cast<size_t>(info.control)] = info.decode(value);
            else if (info.role == Port::ActiveVoices)
                voices_ = static_cast<int>(value);
        } else if (format == uris_.eventTransfer && size >= sizeof(LV2_Atom)) {
            const auto& atom = *static_cast<const LV2_Atom*>(data);
            if (atom.size <= size - sizeof(LV2_Atom))
                receive(atom);
        }
    }

    void Ui::receive(const LV2_Atom& atom)
    {
        const void* body = LV2_ATOM_BODY_CONST(&atom);
        if (lv2_atom_forge_is_object_type(&forge_, atom.type)) {
            const auto& object = reinterpret_cast<const LV2_Atom_Object&>(atom);
            if (object.body.otype == uris_.patchSet)
                receiveProperty(object);
        } else if (atom.type == uris_.oscBlob) {
            receiveMessage(body, atom.size);
        } else if (atom.type == uris_.descriptionPart) {
            receiveDescription(body, atom.size);
        } else if (atom.type == uris_.keysDown && atom.size == sizeof(keysDown_)) {
            std::memcpy(keysDown_.data(), body, sizeof(keysDown_));
        } else if (atom.type == uris_.filesFailed && atom.size == sizeof(filesFailed_)) {
            std::memcpy(&filesFailed_, body, sizeof(filesFailed_));
        } else if (atom.type == uris_.controllerValue && atom.size == sizeof(ControllerValue)) {
            ControllerValue data;
            std::memcpy(&data, body, sizeof(data));
            if (data.controller >= 0 && data.controller < kNumCCs)
                controllers_[data.controller] = data.value;
        } else if (atom.type == uris_.audioLevels) {
            const auto channels = static_cast<size_t>(variant_.channels);
            if (atom.size >= sizeof(LV2_Atom_Vector_Body) + 2 * channels * sizeof(float)) {
                const auto* values = reinterpret_cast<const float*>(static_cast<const uint8_t*>(body) + sizeof(LV2_Atom_Vector_Body));
                std::copy_n(values, channels, levels_);
                for (size_t c = 0; c < channels; ++c)
                    peaks_[c] = std::max(peaks_[c], values[channels + c]);
            }
        }
    }

    void Ui::receiveProperty(const LV2_Atom_Object& object)
    {
        const LV2_Atom* propertyAtom = nullptr;
        const LV2_Atom* value = nullptr;
        lv2_atom_object_get(&object, uris_.patchProperty, &propertyAtom, uris_.patchValue, &value, 0);
        if (!propertyAtom || propertyAtom->type != forge_.URID || !value)
            return;
        const LV2_URID property = reinterpret_cast<const LV2_Atom_URID*>(propertyAtom)->body;

        const auto controller = controllerOfProperty_.find(property);
        if (controller != controllerOfProperty_.end()) {
            if (value->type == forge_.Float && value->size == sizeof(float))
                controllers_[controller->second] = reinterpret_cast<const LV2_Atom_Float*>(value)->body;
            return;
        }
        for (size_t k = 0; k < kNumFiles; ++k) {
            if (property == properties_.files[k] && (value->type == forge_.Path || value->type == forge_.String)) {
                const char* path = static_cast<const char*>(LV2_ATOM_BODY_CONST(value));
                files_[k].assign(path, strnlen(path, value->size));
            }
        }
    }

    void Ui::receiveMessage(const void* data, uint32_t size)
    {
        const char* path;
        const char* sig;
        const sfizz_arg_t* args;
        alignas(sfizz_arg_t) uint8_t buffer[1024];
        if (sfizz_extract_message(data, size, buffer, sizeof(buffer), &path, &sig, &args) <= 0)
            return;
        if (!std::strcmp(path, "/sw/last/current") || !std::strcmp(path, "/event/keyswitch"))
            keyswitch_ = sig[0] == 'i' ? args[0].i : -1;
        else if (!std::strcmp(path, "/mem/buffers") && sig[0] == 'h')
            memory_ = static_cast<size_t>(std::max<int64_t>(args[0].h, 0));
    }

    void Ui::receiveDescription(const void* data, uint32_t size)
    {
        DescriptionPart part;
        if (size < sizeof(part))
            return;
        std::memcpy(&part, data, sizeof(part));
        size -= sizeof(part);

        if (part.offset == 0 || part.serial != descriptionSerial_) {
            descriptionBlob_.clear();
            descriptionSerial_ = part.serial;
            descriptionComplete_ = false; // even if the first part is lost
        }
        if (part.offset != descriptionBlob_.size())
            return; // some parts were lost
        descriptionBlob_.append(static_cast<const char*>(data) + sizeof(part), size);
        descriptionProgress_ = true;
        if (descriptionBlob_.size() < part.total)
            return;
        descriptionComplete_ = true;
        description_ = std::make_shared<InstrumentDescription>(parseDescriptionBlob(descriptionBlob_));
        sendQuery("/sw/last/current");
    }

    // --- LV2 interfaces

    Ui& self(LV2UI_Handle handle) { return *static_cast<Ui*>(handle); }

    LV2UI_Handle instantiate(const LV2UI_Descriptor*, const char* pluginUri, const char*, LV2UI_Write_Function write,
        LV2UI_Controller controller, LV2UI_Widget* widget, const LV2_Feature* const* featureList)
    {
        Ui::Features features;
        // clang-format off
    const char* missing = lv2_features_query(featureList,
        LV2_URID__map, &features.map, true,
        LV2_UI__parent, &features.parent, true,
        LV2_UI__touch, &features.touch, false,
        LV2_UI__resize, &features.resize, false,
        static_cast<const char*>(nullptr));
        // clang-format on
        const auto variant = std::find_if(variants().begin(), variants().end(),
            [pluginUri](const Variant& v) { return !std::strcmp(v.uri, pluginUri); });
        // Without a UI, the host shows its own controls
        if (missing || variant == variants().end() || !Editor::supported())
            return nullptr;

        auto ui = std::make_unique<Ui>(*variant, features, write, controller);
        if (!ui->attach())
            return nullptr;
        *widget = ui->window();
        return ui.release();
    }

    void cleanup(LV2UI_Handle handle) { delete &self(handle); }

    void portEvent(LV2UI_Handle handle, uint32_t port, uint32_t size, uint32_t format, const void* data)
    {
        self(handle).portEvent(port, size, format, data);
    }

    const void* extensionData(const char* uri)
    {
        static const LV2UI_Idle_Interface idle = {
            [](LV2UI_Handle handle) {
                self(handle).idle();
                return 0;
            },
        };
        static const LV2UI_Resize resize = {
            nullptr,
            [](LV2UI_Feature_Handle handle, int width, int height) {
                if (width <= 0 || height <= 0)
                    return 1;
                self(handle).setSize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                return 0;
            },
        };
        if (!std::strcmp(uri, LV2_UI__idleInterface))
            return &idle;
        if (!std::strcmp(uri, LV2_UI__resize))
            return &resize;
        return nullptr;
    }

} // namespace
} // namespace sfizz2

LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor(uint32_t index)
{
    using namespace sfizz2;
    static const LV2UI_Descriptor descriptor = { SFIZZ2_UI_URI, instantiate, cleanup, portEvent, extensionData };
    return index == 0 ? &descriptor : nullptr;
}
