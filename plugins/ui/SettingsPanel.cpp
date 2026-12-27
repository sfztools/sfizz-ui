// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ComputerKeyboard.h"
#include "Files.h"
#include "Panels.h"
#include <algorithm>
#include <cmath>

namespace sfizz2 {

namespace {

    constexpr float kFieldWidth = 168.0f;
    constexpr float kDeviceFieldWidth = 248.0f;
    constexpr float kFieldHeight = 25.0f;
    constexpr float kCellGap = 4.0f;

    /// Something to click, with a text on the left and an icon on the right
    class Field final : public Widget {
    public:
        Field(Context& context, const Icon& icon, std::function<std::string()> text, std::function<void(Field&)> action)
            : Widget(context)
            , icon_(icon)
            , textFunction_(std::move(text))
            , action_(std::move(action))
        {
        }

        std::function<bool()> enabled = [] { return true; };
        std::function<bool()> failed = [] { return false; };
        std::function<std::string()> tip = [] { return std::string(); };

        std::string tooltip() override { return tip(); }

        void refresh() override
        {
            const std::string text = textFunction_();
            const bool isEnabled = enabled();
            const bool hasFailed = failed();
            if (text != text_ || isEnabled != enabled_ || hasFailed != failed_) {
                text_ = text;
                enabled_ = isEnabled;
                failed_ = hasFailed;
                redraw();
            }
        }

    private:
        void paint(Canvas& canvas) override
        {
            canvas.setColor(hovered() && enabled_ ? theme().fieldHovered : theme().field);
            canvas.fill(0, 0, w(), h());
            if (text_.empty()) {
                canvas.setColor(enabled_ ? theme().fieldIcon : theme().fieldHovered);
                drawIcon(canvas, icon_, w() * 0.5f, h() * 0.5f);
                return;
            }
            canvas.setColor(!enabled_ ? theme().secondaryText : failed_ ? theme().warning
                                                                        : theme().text);
            drawElidedText(canvas, text_, Weight::Regular, 12, Align::kLeft, 9, 0, w() - 36, h());
            canvas.setColor(theme().fieldIcon);
            drawIcon(canvas, icon_, w() - 9 - icon_.size * 0.5f, h() * 0.5f);
        }
        void mouseDown(const MouseEvent& event) override
        {
            if (event.isLeftButton() && enabled_)
                action_(*this);
        }

        const Icon& icon_;
        const std::function<std::string()> textFunction_;
        const std::function<void(Field&)> action_;
        std::string text_;
        bool enabled_ = true;
        bool failed_ = false;
    };

    /// What a device does, with more about it in the tooltip
    class StatusText final : public Widget {
    public:
        StatusText(Context& context, std::function<std::string()> text)
            : Widget(context)
            , textFunction_(std::move(text))
        {
        }

        std::function<std::string()> details = [] { return std::string(); };
        std::function<bool()> failed = [] { return false; };
        /// Counter of what makes a light blink, or empty when there is no light
        std::function<std::optional<size_t>()> activity = [] { return std::optional<size_t>(); };

        std::string tooltip() override
        {
            const std::string text = details();
            return !text.empty() ? text : elided_ ? text_
                                                  : std::string();
        }

        void refresh() override
        {
            const long long now = visage::time::milliseconds();
            const std::optional<size_t> count = activity();
            if (count && count_ && *count != *count_)
                litUntil_ = now + 120;
            const std::string text = textFunction_();
            const bool isLit = now < litUntil_;
            const bool hasFailed = failed();
            if (text != text_ || isLit != lit_ || hasFailed != failed_ || count.has_value() != count_.has_value())
                redraw();
            text_ = text;
            lit_ = isLit;
            failed_ = hasFailed;
            count_ = count;
        }

    private:
        void paint(Canvas& canvas) override
        {
            float left = 0.0f;
            if (count_) {
                canvas.setColor(lit_ ? theme().accent : theme().switchOff);
                canvas.fill(0, std::round(h() * 0.5f) - 4, 8, 8);
                left = 16.0f;
            }
            elided_ = textWidth(text_, font(Weight::Regular, 12, 2.0f)) > w() - left;
            canvas.setColor(failed_ ? theme().warning : theme().secondaryText);
            drawElidedText(canvas, text_, Weight::Regular, 12, Align::kLeft, left, 0, w() - left, h());
        }

        const std::function<std::string()> textFunction_;
        std::string text_;
        std::optional<size_t> count_;
        long long litUntil_ = 0;
        bool lit_ = false;
        bool failed_ = false;
        bool elided_ = false;
    };

    class Switch final : public Widget {
    public:
        Switch(Context& context, Control control)
            : Widget(context)
            , param_(paramOf(control))
        {
        }

        void refresh() override
        {
            const bool on = context_.host.value(param_) != 0.0f;
            if (on != on_ && visage::time::milliseconds() >= keepUntil_) {
                on_ = on;
                redraw();
            }
        }

    private:
        void paint(Canvas& canvas) override
        {
            const float top = (h() - 16) * 0.5f;
            canvas.setColor(on_ ? theme().switchOn : theme().switchOff);
            canvas.roundedRectangle(0, top, 30, 16, 8);
            canvas.setColor(on_ ? theme().switchOnHandle : theme().switchOffHandle);
            canvas.circle(on_ ? 16 : 2, top + 2, 12);
        }
        void mouseDown(const MouseEvent& event) override
        {
            if (!event.isLeftButton())
                return;
            on_ = !on_;
            keepUntil_ = visage::time::milliseconds() + 500;
            context_.host.beginEdit(param_);
            context_.host.setValue(param_, on_ ? 1.0f : 0.0f);
            context_.host.endEdit(param_);
            redraw();
        }

        const ParamId param_;
        bool on_ = false;
        long long keepUntil_ = 0;
    };

    /// Usual frequencies, and a field to type another one
    class FrequencyPopup final : public Popup {
    public:
        static constexpr float kWidth = 236.0f;
        static constexpr float kFieldHeight = 42.0f;

        FrequencyPopup(Context& context, float value, std::vector<Menu::Item> items, std::function<void(float)> set)
            : Popup(context)
            , value_(value)
            , set_(std::move(set))
            , field_(context)
            , menu_(context, std::move(items))
        {
            addChild(field_);
            addChild(menu_);
            menu_.setAcceptsKeystrokes(true);
            field_.onEnterKey() += [this] {
                if (const std::optional<float> number = parseNumber(field_.text().toUtf8()))
                    set_(*number);
                context_.overlay->close();
            };
            field_.onEscapeKey() += [this] { context_.overlay->close(true); };
        }

        void opened() override
        {
            menu_.opened();
            field_.begin(decimal(value_, 1));
        }

    private:
        void layout() override
        {
            field_.place(8, 8, 64, 26);
            menu_.place(0, kFieldHeight, w(), h() - kFieldHeight);
        }
        void paint(Canvas& canvas) override
        {
            paintPopupBox(canvas);
            canvas.setColor(theme().popupLabel);
            drawText(canvas, "Hz, from 300 to 500", Weight::Regular, 12, Align::kLeft, 82, 8, 150, 26);
        }

        const float value_;
        const std::function<void(float)> set_;
        TextField field_;
        Menu menu_;
    };

    struct Choice {
        std::string text;
        float value;
        std::string note = {}; // only in the menu
    };

    std::vector<Choice> numbered(std::initializer_list<const char*> names)
    {
        std::vector<Choice> choices;
        for (const char* name : names)
            choices.push_back({ name, static_cast<float>(choices.size()) });
        choices.front().note = "rough";
        choices.back().note = "best, heavy";
        return choices;
    }

} // namespace

struct SettingsPanel::Row {
    std::string label;
    struct Cell {
        std::unique_ptr<Widget> widget;
        float width; // or 0 for what the others leave
        std::function<bool()> shown = {}; // or always
        bool isShown() const { return !shown || shown(); }
    };
    std::vector<Cell> cells;
    std::function<bool()> changed = {}; // whether it has another value than the default one, or never
    bool marked = false; // as changed
};

struct SettingsPanel::Group {
    const char* name;
    const char* scope;
    int column;
    bool basic; // or only shown with all the settings
    std::vector<Row> rows = {};
    float x = 0.0f; // of the heading
    float y = 0.0f;
};

SettingsPanel::SettingsPanel(Context& context, Page page)
    : ScrolledWidget(context)
    , fieldWidth_(page == Page::Devices ? kDeviceFieldWidth : kFieldWidth)
    , more_(context, "Show more", 12, [this] {
        context_.state.allSettings = !context_.state.allSettings;
        scroller_ = {};
        refresh();
        layout();
        redraw();
    })
    , retry_(context, "Try now", 13, [this] { context_.devices->retryAudio(); })
    , hasMore_(page != Page::Devices)
{
    if (page == Page::Devices)
        addDevices();
    else
        addSettings();

    for (Group& group : groups_) {
        for (Row& row : group.rows) {
            for (Row::Cell& cell : row.cells)
                addChild(cell.widget.get());
        }
    }
    addChild(more_, hasMore_);
    addChild(retry_, false);
}

bool SettingsPanel::isShown(const Group& group) const
{
    return group.basic || context_.state.allSettings;
}

int SettingsPanel::numHiddenChanges() const
{
    int count = 0;
    for (const Group& group : groups_) {
        for (const Row& row : group.rows)
            count += !isShown(group) && row.changed && row.changed();
    }
    return count;
}

void SettingsPanel::addSettings()
{
    EditorHost& host = context_.host;

    const auto set = [&host](Control control, float value) {
        host.beginEdit(paramOf(control));
        host.setValue(paramOf(control), value);
        host.endEdit(paramOf(control));
    };
    const auto hasChanged = [&host](Control control) {
        return [&host, control] {
            return host.hasControl(control) && std::abs(host.value(paramOf(control)) - controlSpec(control).fallback) > 1e-4f;
        };
    };

    // A dropdown whose choices are found when it opens
    using Items = std::function<std::vector<Menu::Item>()>;
    const auto dropdown = [this](std::function<std::string()> text, Items items, float width, bool above) {
        return Row::Cell { std::make_unique<Field>(context_, kIconDown, std::move(text), [this, items, width, above](Field& field) {
                              std::vector<Menu::Item> list = items();
                              const float height = Menu::heightFor(list.size());
                              context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(list)), field, width, height, true, above);
                          }),
            width };
    };
    const auto choice = [&](const char* label, Control control, std::vector<Choice> choices) {
        choices.erase(std::remove_if(choices.begin(), choices.end(), [&](const Choice& c) { return !host.acceptsValue(control, c.value); }), choices.end());
        const auto current = [&host, control, choices] {
            const float value = host.value(paramOf(control));
            const auto it = std::find_if(choices.begin(), choices.end(), [value](const Choice& c) { return std::abs(c.value - value) < 0.5f; });
            return it != choices.end() ? it->text : std::to_string(std::lround(value));
        };
        Row row { label, {}, hasChanged(control) };
        row.cells.push_back(dropdown(
            current,
            [set, control, choices, current] {
                std::vector<Menu::Item> items;
                for (const Choice& c : choices) {
                    std::string text = c.text;
                    const bool isDefault = c.value == controlSpec(control).fallback;
                    if (isDefault)
                        text += c.note.empty() ? " (default)" : " (best, default)";
                    else if (!c.note.empty())
                        text += " (" + c.note + ")";
                    items.push_back({ text, c.text == current(), [set, control, c] { set(control, c.value); } });
                }
                return items;
            },
            fieldWidth_, false));
        return row;
    };
    const auto toggle = [&](const char* label, Control control) {
        Row row { label, {}, hasChanged(control) };
        row.cells.push_back({ std::make_unique<Switch>(context_, control), 30 });
        return row;
    };
    const auto fileRow = [&](const char* label, FileKind kind, const char* fallback) {
        const auto chosen = [&host, kind] { return !host.file(kind).empty(); };
        Row row { label, {}, chosen };
        auto file = std::make_unique<Field>(
            context_, kIconFolder, [&host, kind, fallback] {
                const std::string path = host.file(kind);
                return path.empty() ? fallback : stemOf(path); },
            [this, kind](Field&) { context_.chooseFile(kind); });
        file->failed = [&host, kind] { return host.fileFailed(kind); };
        file->tip = [&host, kind] { return (host.fileFailed(kind) ? "Can\u2019t open " : "") + host.file(kind); };
        row.cells.push_back({ std::move(file), 0 });
        auto reset = std::make_unique<Field>(
            context_, kIconCross, [] { return std::string(); }, [&host, kind](Field&) { host.setFile(kind, ""); });
        reset->tip = [kind] { return kind == FileKind::Scala ? "Back to equal temperament" : "Back to none"; };
        row.cells.push_back({ std::move(reset), kFieldHeight, chosen });
        return row;
    };

    const char* const project = context_.devices ? "" : "saved in the project";
    const char* const program = context_.devices ? "" : "for all projects";

    // --- Playing

    constexpr float kValueWidth = 70.0f; // for "Hard 100"
    Group playing { "Playing", project, 0, true };
    const ControlSpec& volumeSpec = controlSpec(Control::Volume);
    Row volume { "Master volume", {} };
    volume.cells.push_back({ std::make_unique<Slider>(context_, SliderSpec { SliderSpec::Kind::Decibels, paramOf(Control::Volume), "", "Volume of the plugin, whatever the instrument", 0, kValueWidth, volumeSpec.fallback, -60.0f, volumeSpec.max }),
        fieldWidth_ });
    playing.rows.push_back(std::move(volume));
    if (host.hasControl(Control::VelocityCurve)) {
        const ControlSpec& curveSpec = controlSpec(Control::VelocityCurve);
        Row curve { "Velocity curve", {} };
        curve.cells.push_back({ std::make_unique<Slider>(context_, SliderSpec { SliderSpec::Kind::VelocityCurve, paramOf(Control::VelocityCurve), "", "Soft: play loud with less force. Hard: play loud with more force", 0, kValueWidth, curveSpec.fallback, curveSpec.min, curveSpec.max }),
            fieldWidth_ });
        playing.rows.push_back(std::move(curve));
    }

    // A mapping file sets the pitch and the root key instead
    const auto withoutMapping = [&host] { return !host.hasFile(FileKind::Kbm) || host.file(FileKind::Kbm).empty(); };

    Row frequency { "Concert pitch", {} };
    auto frequencyField = std::make_unique<Field>(
        context_, kIconDown, [&host] { return decimal(host.value(paramOf(Control::TuningFrequency)), 1) + " Hz"; },
        [this, &host, set](Field& field) {
            static const Choice presets[] = {
                { "English pitchpipe 380 (1720)", 380.0f },
                { "Handel fork 409 (1780)", 409.0f },
                { "Baroque 415", 415.0f },
                { "Handel fork 422.5 (1740)", 422.5f },
                { "Dresden opera 423.2 (1815)", 423.2f },
                { "French Law 435 (1859)", 435.0f },
                { "British Phil 439 (1896)", 439.0f },
                { "International 440", 440.0f },
                { "European 442", 442.0f },
                { "Germany, China 445", 445.0f },
                { "La Scala in Milan 451 (18th)", 451.0f },
            };
            const float value = host.value(paramOf(Control::TuningFrequency));
            const auto setFrequency = [set](float frequency) { set(Control::TuningFrequency, std::clamp(frequency, 300.0f, 500.0f)); };
            std::vector<Menu::Item> items;
            for (const Choice& preset : presets)
                items.push_back({ preset.text, std::abs(preset.value - value) < 0.05f, [setFrequency, frequency = preset.value] { setFrequency(frequency); } });
            const float height = 216.0f;
            context_.overlay->openAt(std::make_unique<FrequencyPopup>(context_, value, std::move(items), setFrequency),
                field, FrequencyPopup::kWidth, height, true, false);
        });
    frequencyField->enabled = withoutMapping;
    frequency.cells.push_back({ std::move(frequencyField), fieldWidth_ });
    playing.rows.push_back(std::move(frequency));
    playing.rows.push_back(toggle("Sustain cancels release", Control::SustainCancelsRelease));
    groups_.push_back(std::move(playing));

    // --- Tuning

    Group tuning { "Tuning", project, 0, false };
    tuning.rows.push_back(fileRow("Scale (.scl)", FileKind::Scala, "Equal temperament"));
    if (host.hasFile(FileKind::Kbm))
        tuning.rows.push_back(fileRow("Key mapping (.kbm)", FileKind::Kbm, "None"));

    const auto rootKey = [&host] { return std::clamp(static_cast<int>(std::lround(host.value(paramOf(Control::ScalaRootKey)))), 0, 127); };
    Row root { "Root key", {}, hasChanged(Control::ScalaRootKey) };
    root.cells.push_back(dropdown(
        [rootKey] { return std::string(pitchClassName(rootKey())); },
        [set, rootKey] {
            std::vector<Menu::Item> items;
            for (int note = 0; note < 12; ++note) {
                const int key = rootKey() / 12 * 12 + note;
                if (key <= 127)
                    items.push_back({ pitchClassName(note), note == rootKey() % 12, [set, key] { set(Control::ScalaRootKey, static_cast<float>(key)); } });
            }
            return items;
        },
        82, true));
    root.cells.push_back(dropdown(
        [rootKey] { return std::to_string(rootKey() / 12 - 1); },
        [set, rootKey] {
            std::vector<Menu::Item> items;
            for (int octave = 0; octave <= 10; ++octave) {
                const int key = octave * 12 + rootKey() % 12;
                if (key <= 127)
                    items.push_back({ std::to_string(octave - 1), octave == rootKey() / 12, [set, key] { set(Control::ScalaRootKey, static_cast<float>(key)); } });
            }
            return items;
        },
        82, true));
    for (Row::Cell& cell : root.cells)
        static_cast<Field&>(*cell.widget).enabled = withoutMapping;
    tuning.rows.push_back(std::move(root));

    Row stretch { "Stretch", {}, hasChanged(Control::StretchedTuning) };
    stretch.cells.push_back({ std::make_unique<Slider>(context_, SliderSpec { SliderSpec::Kind::Percent, paramOf(Control::StretchedTuning), "", "Widen the octaves, as piano tuners do", 0, 46, 0.0f }), fieldWidth_ });
    tuning.rows.push_back(std::move(stretch));
    groups_.push_back(std::move(tuning));

    // --- Program

    Group display { "Program", program, 1, true };
    Row theme { "Theme", {} };
    theme.cells.push_back(dropdown(
        [this] { return context_.preferences.theme; },
        [this] {
            std::vector<Menu::Item> items;
            for (const std::string& name : Theme::names())
                items.push_back({ name, name == context_.preferences.theme, [this, name] { context_.setTheme(name); } });
            return items;
        },
        fieldWidth_, false));
    display.rows.push_back(std::move(theme));

    Row folder { "Instrument folder", {} };
    auto folderField = std::make_unique<Field>(
        context_, kIconFolder, [this] {
        const std::string name = folderName(context_.preferences.folder);
        return name.empty() ? "None" : name; },
        [this](Field&) { context_.chooseUserFolder(); });
    folderField->tip = [this] { return context_.preferences.folder; };
    folder.cells.push_back({ std::move(folderField), fieldWidth_ });
    display.rows.push_back(std::move(folder));

    Row zoom { "Zoom", {} };
    zoom.cells.push_back(dropdown(
        [this] { return std::to_string(context_.state.zoom) + "%"; },
        [this] {
            std::vector<Menu::Item> items;
            for (int percent = 100; percent <= 300; percent += 25)
                items.push_back({ std::to_string(percent) + "%", percent == context_.state.zoom, [this, percent] { context_.setZoom(percent); } });
            return items;
        },
        fieldWidth_, false));
    display.rows.push_back(std::move(zoom));

    groups_.push_back(std::move(display));

    // --- Engine

    const std::vector<Choice> sampleQualities = numbered({ "Nearest", "Linear", "Polynomial", "Sinc 8", "Sinc 12",
        "Sinc 16", "Sinc 24", "Sinc 36", "Sinc 48", "Sinc 60", "Sinc 72" });
    const std::vector<Choice> oscillatorQualities = numbered({ "Nearest", "Linear", "High", "Dual-High" });
    Group engine { "Engine", project, 1, false };
    std::vector<Choice> voices;
    for (int count : { 1, 2, 4, 8, 16, 32, 64, 96, 128, 160, 192, 224, 256 })
        voices.push_back({ std::to_string(count), static_cast<float>(count) });
    engine.rows.push_back(choice("Max voices", Control::Polyphony, std::move(voices)));
    std::vector<Choice> preloads;
    for (int frames = 1024; frames <= 65536; frames *= 2)
        preloads.push_back({ std::to_string(frames * 4 / 1024) + " kB", static_cast<float>(frames) });
    engine.rows.push_back(choice("Preload size", Control::PreloadSize, std::move(preloads)));
    engine.rows.push_back(choice("Sample quality", Control::SampleQuality, sampleQualities));
    if (host.hasControl(Control::FreewheelingSampleQuality))
        engine.rows.push_back(choice("\u2026 when exporting", Control::FreewheelingSampleQuality, sampleQualities));
    engine.rows.push_back(choice("Oscillator quality", Control::OscillatorQuality, oscillatorQualities));
    if (host.hasControl(Control::FreewheelingOscillatorQuality))
        engine.rows.push_back(choice("\u2026 when exporting", Control::FreewheelingOscillatorQuality, oscillatorQualities));
    if (host.hasControl(Control::LegacyLevels))
        engine.rows.push_back(toggle("Levels of sfizz 1", Control::LegacyLevels));
    groups_.push_back(std::move(engine));
}

void SettingsPanel::addDevices()
{
    DeviceSettings& devices = *context_.devices;
    using Setting = DeviceSettings::Setting;

    const auto choice = [&](const char* label, Setting setting) {
        Row row { label, {} };
        auto field = std::make_unique<Field>(
            context_, kIconDown, [&devices, setting] { return devices.currentName(setting); },
            [this, &devices, setting](Field& opened) {
                std::vector<Menu::Item> items;
                for (const DeviceSettings::Choice& c : devices.choices(setting))
                    items.push_back({ c.name, c.current, [&devices, setting, id = c.id] { devices.choose(setting, id); } });
                const float height = Menu::heightFor(items.size());
                context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(items)), opened, fieldWidth_, height, true, false);
            });
        row.cells.push_back({ std::move(field), fieldWidth_ });
        return row;
    };
    Group audio { "Audio", "", 0, true };
    audio.rows.push_back(choice("Output", Setting::Output));
    audio.rows.push_back(choice("Response", Setting::BufferSize));
    if (devices.choices(Setting::System).size() > 2) // the automatic one and another
        audio.rows.push_back(choice("Audio driver", Setting::System));
    auto audioStatus = std::make_unique<StatusText>(context_, [&devices] { return devices.audioStatus(); });
    audioStatus->details = [&devices] { return devices.audioDetails(); };
    audioStatus->failed = [&devices] { return !devices.audioRunning(); };
    audio.rows.push_back({ "Status", {} });
    audio.rows.back().cells.push_back({ std::move(audioStatus), fieldWidth_ });
    groups_.push_back(std::move(audio));

    Group midi { "MIDI", "", 1, true };
    midi.rows.push_back(choice("Keyboard", Setting::MidiInput));
    auto midiStatus = std::make_unique<StatusText>(context_, [&devices] { return devices.midiStatus(); });
    midiStatus->activity = [&devices] { return devices.midiConnected() ? std::optional<size_t>(devices.midiMessages()) : std::nullopt; };
    midiStatus->details = [&devices] { return devices.midiConnected() ? devices.midiStatus() + ". The light blinks when a message arrives." : std::string(); };
    midi.rows.push_back({ "Status", {} });
    midi.rows.back().cells.push_back({ std::move(midiStatus), fieldWidth_ });
    auto letters = std::make_unique<StatusText>(context_, [this] {
        const ComputerKeyboard& keyboard = *context_.computerKeyboard;
        return "Play from " + noteName(keyboard.firstKey()) + ", velocity " + std::to_string(keyboard.velocity());
    });
    letters->details = [] { return std::string("As on a US keyboard: A W S E D F\u2026 play the notes, Z X change the octave, C V the velocity"); };
    midi.rows.push_back({ "Letter keys", {} });
    midi.rows.back().cells.push_back({ std::move(letters), fieldWidth_ });
    groups_.push_back(std::move(midi));
}

SettingsPanel::~SettingsPanel() = default;

void SettingsPanel::refresh()
{
    bool changed = false;
    for (Group& group : groups_) {
        for (Row& row : group.rows) {
            const bool marked = row.changed && row.changed();
            if (marked != row.marked)
                redraw();
            row.marked = marked;
            for (Row::Cell& cell : row.cells) {
                const bool shown = isShown(group) && cell.isShown();
                changed = changed || shown != cell.widget->isVisible();
                cell.widget->setVisible(shown);
                if (shown)
                    cell.widget->refresh();
            }
        }
    }
    const bool noSound = !hasMore_ && !context_.devices->audioRunning();
    if (noSound != noSound_ || changed) {
        noSound_ = noSound;
        retry_.setVisible(noSound);
        layout();
        redraw();
    }
    if (hasMore_) {
        const int hidden = context_.state.allSettings ? 0 : numHiddenChanges();
        const std::string text = context_.state.allSettings ? "Show less" : hidden > 0 ? "Show more (" + std::to_string(hidden) + " changed)"
                                                                                       : "Show more";
        if (more_.setText(text))
            more_.place(20, more_.y() / context_.zoom, more_.preferredWidth(), kFieldHeight);
    }
}

namespace {
    constexpr float kTop = 16.0f;
    constexpr float kRowHeight = 26.0f;
    constexpr float kHeading = 21.0f;
    constexpr float kGroupGap = 14.0f;
    constexpr float kColumnGap = 56.0f;
    constexpr float kButtonMargin = 6.0f;
    constexpr float kNoSoundTop = 14.0f;
    constexpr float kNoSoundHeight = 58.0f;
}

void SettingsPanel::layout()
{
    const float column = (w() - 40 - kColumnGap) * 0.5f;
    // The same with all the settings or not and at any height, so that nothing moves
    const float top = noSound_ ? kNoSoundTop + kNoSoundHeight + 20 : kTop;

    float bottoms[2] = { top, top }; // of the columns
    for (const Group& group : groups_) {
        float& bottom = bottoms[group.column];
        if (isShown(group))
            bottom += (bottom > top ? kGroupGap : 0.0f) + kHeading + kRowHeight * static_cast<float>(group.rows.size());
    }
    const float withButton = hasMore_ ? bottoms[0] + 2 * kButtonMargin + kFieldHeight : 0.0f;
    scroller_.setSizes(std::max({ bottoms[0], bottoms[1], withButton }), h());
    const float scroll = scroller_.position();
    more_.place(20, std::max(h(), withButton) - kButtonMargin - kFieldHeight - scroll, more_.preferredWidth(), kFieldHeight);
    retry_.place(w() - 20 - 16 - retry_.preferredWidth(), kNoSoundTop + 15 - scroll, retry_.preferredWidth(), 28);

    float next[2] = { top - scroll, top - scroll };
    for (Group& group : groups_) {
        if (!isShown(group))
            continue;
        group.x = 20 + static_cast<float>(group.column) * (column + kColumnGap);
        group.y = next[group.column];
        float y = group.y + kHeading;
        for (Row& row : group.rows) {
            float left = fieldWidth_ + kCellGap; // for the cell without a width
            for (const Row::Cell& cell : row.cells)
                left -= cell.isShown() ? cell.width + kCellGap : 0.0f;
            float x = group.x + column - fieldWidth_;
            for (Row::Cell& cell : row.cells) {
                if (!cell.isShown())
                    continue;
                const float width = cell.width > 0.0f ? cell.width : left;
                cell.widget->place(x, y + (kRowHeight - kFieldHeight) * 0.5f, width, kFieldHeight);
                x += width + kCellGap;
            }
            y += kRowHeight;
        }
        next[group.column] = y + kGroupGap;
    }
}

void SettingsPanel::paint(Canvas& canvas)
{
    const float column = (w() - 40 - kColumnGap) * 0.5f;
    if (noSound_) {
        const float top = kNoSoundTop - scroller_.position();
        const float width = w() - 40;
        canvas.setColor(theme().warning);
        canvas.fill(20, top, width, 1);
        canvas.fill(20, top + kNoSoundHeight - 1, width, 1);
        canvas.fill(20, top, 1, kNoSoundHeight);
        canvas.fill(19 + width, top, 1, kNoSoundHeight);
        drawText(canvas, "No sound: the audio output can\u2019t start", Weight::SemiBold, 13, Align::kLeft, 36, top + 10, width - 120, 19);
        canvas.setColor(theme().label);
        drawText(canvas, "It may be unplugged, or another program may be using it. sfizz keeps trying.", Weight::Regular, 13, Align::kLeft,
            36, top + 29, width - 120, 19);
    }
    for (const Group& group : groups_) {
        if (!isShown(group))
            continue;
        canvas.setColor(theme().text);
        drawText(canvas, group.name, Weight::SemiBold, 12, Align::kLeft, group.x, group.y, column, 18);
        canvas.setColor(theme().secondaryText);
        const float name = textWidth(group.name, font(Weight::SemiBold, 12, 2.0f));
        drawText(canvas, group.scope, Weight::Regular, 12, Align::kLeft, group.x + name + 8, group.y, column - name - 8, 18);
        for (size_t r = 0; r < group.rows.size(); ++r) {
            const float y = group.y + kHeading + static_cast<float>(r) * kRowHeight;
            canvas.setColor(theme().label);
            drawText(canvas, group.rows[r].label, Weight::Regular, 13, Align::kLeft, group.x, y, column - fieldWidth_, kRowHeight);
            if (group.rows[r].marked) {
                canvas.setColor(theme().accent);
                canvas.circle(group.x - 10, y + kRowHeight * 0.5f - 2, 4);
            }
        }
    }
    scroller_.paint(canvas, theme(), w());
}

} // namespace sfizz2
