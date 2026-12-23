// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Files.h"
#include "Panels.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace sfizz2 {

namespace {

    constexpr float kFieldWidth = 148.0f;
    constexpr float kDeviceFieldWidth = 248.0f;
    constexpr float kFieldHeight = 25.0f;

    /// Something to click, with a text on the left and an icon on the right
    class Field final : public Widget {
    public:
        Field(Context& context, const Icon* icon, std::function<std::string()> text, std::function<void(Field&)> action)
            : Widget(context)
            , icon_(icon)
            , textFunction_(std::move(text))
            , action_(std::move(action))
        {
        }

        std::function<bool()> enabled = [] { return true; };
        std::string tip;

        std::string tooltip() override { return tip; }

        void refresh() override
        {
            const std::string text = textFunction_();
            const bool isEnabled = enabled();
            if (text != text_ || isEnabled != enabled_) {
                text_ = text;
                enabled_ = isEnabled;
                redraw();
            }
        }

    private:
        void paint(Canvas& canvas) override
        {
            canvas.setColor(hovered() && enabled_ ? theme().fieldHovered : theme().field);
            canvas.fill(0, 0, w(), h());
            canvas.setColor(enabled_ ? theme().text : theme().secondaryText);
            if (text_.empty()) {
                canvas.setColor(theme().fieldIcon);
                drawIcon(canvas, *icon_, w() * 0.5f, h() * 0.5f);
                return;
            }
            const float width = w() - 18 - (icon_ ? 18 : 0);
            drawText(canvas, elide(text_, font(Weight::Regular, 12), width), Weight::Regular, 12,
                icon_ ? Align::kLeft : Align::kCenter, 9, 0, width + (icon_ ? 6 : 0), h());
            if (icon_) {
                canvas.setColor(theme().fieldIcon);
                drawIcon(canvas, *icon_, w() - 9 - icon_->size * 0.5f, h() * 0.5f);
            }
        }
        void mouseDown(const MouseEvent& event) override
        {
            if (event.isLeftButton() && enabled_)
                action_(*this);
        }

        const Icon* const icon_; // or null
        const std::function<std::string()> textFunction_;
        const std::function<void(Field&)> action_;
        std::string text_;
        bool enabled_ = true;
    };

    /// A text which changes on its own. It is in the tooltip if it is too long.
    class StatusText final : public Widget {
    public:
        StatusText(Context& context, std::function<std::string()> text)
            : Widget(context)
            , textFunction_(std::move(text))
        {
        }
        std::string tooltip() override { return elided_ ? text_ : std::string(); }

        void refresh() override
        {
            const std::string text = textFunction_();
            if (text != text_) {
                text_ = text;
                redraw();
            }
        }

    private:
        void paint(Canvas& canvas) override
        {
            const std::string shown = elide(text_, font(Weight::Regular, 12), w());
            elided_ = shown != text_;
            canvas.setColor(theme().secondaryText);
            drawText(canvas, shown, Weight::Regular, 12, Align::kLeft, 0, 0, w() + 6, h());
        }

        const std::function<std::string()> textFunction_;
        std::string text_;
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
                char* end = nullptr;
                const std::string text = field_.text().toUtf8();
                const float number = std::strtof(text.c_str(), &end);
                if (end != text.c_str() && std::isfinite(number))
                    set_(number);
                context_.overlay->close();
            };
            field_.onEscapeKey() += [this] { context_.overlay->close(true); };
        }

        void opened() override
        {
            menu_.opened();
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f", value_);
            field_.begin(text);
        }

    private:
        void layout() override
        {
            field_.place(8, 8, 64, 26);
            menu_.place(0, kFieldHeight, w(), h() - kFieldHeight);
        }
        void paint(Canvas& canvas) override
        {
            paintBackground(canvas);
            canvas.setColor(theme().popupLabel);
            drawText(canvas, "Hz, from 300 to 500", Weight::Regular, 12, Align::kLeft, 82, 8, 150, 26);
        }

        const float value_;
        const std::function<void(float)> set_;
        TextField field_;
        Menu menu_;
    };

    /// A setting of the user, not read from the disk each time
    template <class T>
    std::function<T()> cached(T (*read)())
    {
        return [read, value = T {}, time = 0ll]() mutable {
            const long long now = visage::time::milliseconds();
            if (time == 0 || now - time > 1000) {
                value = read();
                time = now;
            }
            return value;
        };
    }

    struct Choice {
        std::string text;
        float value;
    };

    std::vector<Choice> numbered(std::initializer_list<const char*> names)
    {
        std::vector<Choice> choices;
        for (const char* name : names)
            choices.push_back({ name, static_cast<float>(choices.size()) });
        return choices;
    }

} // namespace

struct SettingsPanel::Row {
    std::string label;
    struct Cell {
        std::unique_ptr<Widget> widget;
        float width;
    };
    std::vector<Cell> cells;
};

struct SettingsPanel::Group {
    const char* name;
    std::vector<Row> rows;
};

SettingsPanel::SettingsPanel(Context& context, Page page)
    : Widget(context)
    , fieldWidth_(page == Page::Devices ? kDeviceFieldWidth : kFieldWidth)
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
}

void SettingsPanel::addSettings()
{
    EditorHost& host = context_.host;

    const auto set = [&host](Control control, float value) {
        host.beginEdit(paramOf(control));
        host.setValue(paramOf(control), value);
        host.endEdit(paramOf(control));
    };

    // A dropdown whose choices are found when it opens
    using Items = std::function<std::vector<Menu::Item>()>;
    const auto dropdown = [this](std::function<std::string()> text, Items items, float width, bool above) {
        return Row::Cell { std::make_unique<Field>(context_, &kIconDown, std::move(text), [this, items, width, above](Field& field) {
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
            const auto it = std::find_if(choices.begin(), choices.end(), [value](const Choice& c) { return c.value == value; });
            return it != choices.end() ? it->text : std::to_string(std::lround(value));
        };
        Row row { label, {} };
        row.cells.push_back(dropdown(
            current,
            [set, control, choices, current] {
                std::vector<Menu::Item> items;
                for (const Choice& c : choices)
                    items.push_back({ c.text, c.text == current(), [set, control, c] { set(control, c.value); } });
                return items;
            },
            kFieldWidth, false));
        return row;
    };
    const auto toggle = [&](const char* label, Control control) {
        Row row { label, {} };
        row.cells.push_back({ std::make_unique<Switch>(context_, control), 30 });
        return row;
    };
    const auto fileRow = [&](const char* label, FileKind kind, const char* fallback) {
        Row row { label, {} };
        row.cells.push_back({ std::make_unique<Field>(
                                  context_, &kIconFolder, [&host, kind, fallback] {
                                      const std::string path = host.file(kind);
                                      return path.empty() ? fallback : stemOf(path); }, [this, kind](Field&) { context_.chooseFile(kind); }),
            kFieldWidth - 4 - kFieldHeight });
        auto reset = std::make_unique<Field>(
            context_, &kIconReset, [] { return std::string(); }, [&host, kind](Field&) { host.setFile(kind, ""); });
        reset->tip = "Use the default";
        row.cells.push_back({ std::move(reset), kFieldHeight });
        return row;
    };

    // --- Engine

    Group engine { "Engine", {} };
    std::vector<Choice> voices;
    for (int count : { 1, 2, 4, 8, 16, 32, 64, 96, 128, 160, 192, 224, 256 })
        voices.push_back({ std::to_string(count), static_cast<float>(count) });
    engine.rows.push_back(choice("Max voices", Control::Polyphony, std::move(voices)));
    std::vector<Choice> preloads;
    for (int frames = 1024; frames <= 65536; frames *= 2)
        preloads.push_back({ std::to_string(frames * 4 / 1024) + " kB", static_cast<float>(frames) });
    engine.rows.push_back(choice("Preload size", Control::PreloadSize, std::move(preloads)));
    engine.rows.push_back(toggle("Sustain cancels release", Control::SustainCancelsRelease));
    if (host.hasControl(Control::LegacyLevels))
        engine.rows.push_back(toggle("Levels of sfizz 1", Control::LegacyLevels));
    groups_.push_back(std::move(engine));

    // --- Rendering quality

    const std::vector<Choice> sampleQualities = numbered({ "Nearest", "Linear", "Polynomial", "Sinc 8", "Sinc 12",
        "Sinc 16", "Sinc 24", "Sinc 36", "Sinc 48", "Sinc 60", "Sinc 72" });
    const std::vector<Choice> oscillatorQualities = numbered({ "Nearest", "Linear", "High", "Dual-High" });
    Group quality { "Rendering quality", {} };
    quality.rows.push_back(choice("Sample", Control::SampleQuality, sampleQualities));
    if (host.hasControl(Control::FreewheelingSampleQuality))
        quality.rows.push_back(choice("Sample, offline", Control::FreewheelingSampleQuality, sampleQualities));
    quality.rows.push_back(choice("Oscillator", Control::OscillatorQuality, oscillatorQualities));
    if (host.hasControl(Control::FreewheelingOscillatorQuality))
        quality.rows.push_back(choice("Oscillator, offline", Control::FreewheelingOscillatorQuality, oscillatorQualities));
    groups_.push_back(std::move(quality));

    // --- Tuning

    Group tuning { "Tuning", {} };
    tuning.rows.push_back(fileRow("Scala file", FileKind::Scala, "Equal temperament"));
    if (host.hasFile(FileKind::Kbm))
        tuning.rows.push_back(fileRow("Keyboard mapping", FileKind::Kbm, "None"));

    // A mapping file sets these two instead
    const auto withoutMapping = [&host] { return !host.hasFile(FileKind::Kbm) || host.file(FileKind::Kbm).empty(); };

    const auto rootKey = [&host] { return static_cast<int>(std::lround(host.value(paramOf(Control::ScalaRootKey)))); };
    Row root { "Root key", {} };
    root.cells.push_back(dropdown(
        [rootKey] { const std::string name = noteName(rootKey() % 12); return name.substr(0, name.size() - 2); },
        [set, rootKey] {
            std::vector<Menu::Item> items;
            for (int note = 0; note < 12; ++note) {
                const std::string name = noteName(note);
                const int key = std::min(127, rootKey() / 12 * 12 + note);
                items.push_back({ name.substr(0, name.size() - 2), note == rootKey() % 12, [set, key] { set(Control::ScalaRootKey, static_cast<float>(key)); } });
            }
            return items;
        },
        72, true));
    root.cells.push_back(dropdown(
        [rootKey] { return std::to_string(rootKey() / 12 - 1); },
        [set, rootKey] {
            std::vector<Menu::Item> items;
            for (int octave = 0; octave <= 10; ++octave) {
                const int key = std::min(127, octave * 12 + rootKey() % 12);
                items.push_back({ std::to_string(octave - 1), octave == rootKey() / 12, [set, key] { set(Control::ScalaRootKey, static_cast<float>(key)); } });
            }
            return items;
        },
        72, true));
    for (Row::Cell& cell : root.cells)
        static_cast<Field&>(*cell.widget).enabled = withoutMapping;
    tuning.rows.push_back(std::move(root));

    Row frequency { "Frequency", {} };
    auto frequencyField = std::make_unique<Field>(
        context_, &kIconDown, [&host] {
            char text[32];
            std::snprintf(text, sizeof(text), "%.1f Hz", host.value(paramOf(Control::TuningFrequency)));
            return std::string(text); },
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
                items.push_back({ preset.text, std::abs(preset.value - value) < 0.05f, [setFrequency, &preset] { setFrequency(preset.value); } });
            const float height = 216.0f;
            context_.overlay->openAt(std::make_unique<FrequencyPopup>(context_, value, std::move(items), setFrequency),
                field, FrequencyPopup::kWidth, height, true, true);
        });
    frequencyField->enabled = withoutMapping;
    frequency.cells.push_back({ std::move(frequencyField), kFieldWidth });
    tuning.rows.push_back(std::move(frequency));

    Row stretch { "Stretch", {} };
    stretch.cells.push_back({ std::make_unique<Slider>(context_, SliderSpec { SliderSpec::Kind::Percent, paramOf(Control::StretchedTuning), "", "", 0, 46, 0.0f }), kFieldWidth });
    tuning.rows.push_back(std::move(stretch));
    groups_.push_back(std::move(tuning));

    // --- Interface

    Group display { "Interface", {} };
    Row theme { "Theme", {} };
    theme.cells.push_back(dropdown(
        cached(Theme::currentName),
        [this] {
            std::vector<Menu::Item> items;
            const std::string current = Theme::currentName();
            for (const std::string& name : Theme::names())
                items.push_back({ name, name == current, [this, name] { context_.setTheme(name); } });
            return items;
        },
        kFieldWidth, true));
    display.rows.push_back(std::move(theme));

    Row folder { "User SFZ folder", {} };
    folder.cells.push_back({ std::make_unique<Field>(
                                 context_, &kIconFolder, [read = cached(userFolder)] {
                                     const std::string path = read();
                                     const std::string name = path.substr(path.find_last_of("/\\") + 1);
                                     return name.empty() ? path : name; }, [this](Field&) { context_.chooseUserFolder(); }),
        kFieldWidth });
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
        kFieldWidth, true));
    display.rows.push_back(std::move(zoom));

    Row standard { "Default zoom", {} };
    standard.cells.push_back({ std::make_unique<Field>(
                                   context_, nullptr, [this, read = cached(defaultZoom)] {
                                       const int zoom = read();
                                       return zoom == context_.state.zoom ? std::to_string(zoom) + "%, as now" : "Use current"; },
                                   [this](Field&) { setDefaultZoom(context_.state.zoom); }),
        kFieldWidth });
    display.rows.push_back(std::move(standard));
    groups_.push_back(std::move(display));

}

void SettingsPanel::addDevices()
{
    DeviceSettings& devices = *context_.devices;
    using Setting = DeviceSettings::Setting;

    const auto choice = [&](const char* label, Setting setting) {
        Row row { label, {} };
        auto field = std::make_unique<Field>(
            context_, &kIconDown, [&devices, setting] { return devices.currentName(setting); },
            [this, &devices, setting](Field& opened) {
                std::vector<Menu::Item> items;
                for (const DeviceSettings::Choice& c : devices.choices(setting))
                    items.push_back({ c.name, c.current, [&devices, setting, id = c.id] { devices.choose(setting, id); } });
                const float height = Menu::heightFor(items.size());
                context_.overlay->openAt(std::make_unique<Menu>(context_, std::move(items)), opened, kDeviceFieldWidth, height, true, false);
            });
        row.cells.push_back({ std::move(field), kDeviceFieldWidth });
        return row;
    };
    const auto status = [&](std::function<std::string()> text) {
        Row row { "Status", {} };
        row.cells.push_back({ std::make_unique<StatusText>(context_, std::move(text)), kDeviceFieldWidth });
        return row;
    };

    Group audio { "Audio", {} };
    if (devices.choices(Setting::System).size() > 2) // the automatic one and another
        audio.rows.push_back(choice("System", Setting::System));
    audio.rows.push_back(choice("Output", Setting::Output));
    audio.rows.push_back(choice("Buffer size", Setting::BufferSize));
    audio.rows.push_back(status([&devices] { return devices.audioStatus(); }));
    groups_.push_back(std::move(audio));

    Group midi { "MIDI", {} };
    midi.rows.push_back(choice("Input", Setting::MidiInput));
    midi.rows.push_back(status([&devices] { return devices.midiStatus(); }));
    groups_.push_back(std::move(midi));
}

SettingsPanel::~SettingsPanel() = default;

void SettingsPanel::refresh()
{
    for (Group& group : groups_) {
        for (Row& row : group.rows) {
            for (Row::Cell& cell : row.cells)
                cell.widget->refresh();
        }
    }
}

namespace {
    constexpr float kHeading = 21.0f;
    constexpr float kRowHeight = 29.0f;
    constexpr float kGroupGap = 14.0f;
    constexpr float kColumnGap = 56.0f;
}

void SettingsPanel::layout()
{
    const float column = (w() - 40 - kColumnGap) * 0.5f;
    const auto heightOf = [](const Group& group) { return kHeading + kRowHeight * static_cast<float>(group.rows.size()); };
    const float upper = std::max(heightOf(groups_[0]), heightOf(groups_[1]));
    const float lower = groups_.size() > 2 ? std::max(heightOf(groups_[2]), heightOf(groups_[3])) : 0.0f;
    const float top = std::max(0.0f, (h() - upper - lower - kGroupGap) * 0.5f);
    for (size_t g = 0; g < groups_.size(); ++g) {
        const float left = 20 + static_cast<float>(g % 2) * (column + kColumnGap);
        float y = top + kHeading + (g < 2 ? 0.0f : upper + kGroupGap);
        for (Row& row : groups_[g].rows) {
            float x = left + column - fieldWidth_;
            for (Row::Cell& cell : row.cells) {
                cell.widget->place(x, y + 2, cell.width, kFieldHeight);
                x += cell.width + 4;
            }
            y += kRowHeight;
        }
    }
}

void SettingsPanel::paint(Canvas& canvas)
{
    const float column = (w() - 40 - kColumnGap) * 0.5f;
    for (size_t g = 0; g < groups_.size(); ++g) {
        const float left = 20 + static_cast<float>(g % 2) * (column + kColumnGap);
        const float first = (groups_[g].rows.front().cells.front().widget->y() / context_.zoom) - 2;
        canvas.setColor(theme().accent);
        drawText(canvas, groups_[g].name, Weight::SemiBold, 12, Align::kLeft, left, first - kHeading, column, 18);
        canvas.setColor(theme().label);
        for (size_t r = 0; r < groups_[g].rows.size(); ++r)
            drawText(canvas, groups_[g].rows[r].label, Weight::Regular, 13, Align::kLeft,
                left, first + static_cast<float>(r) * kRowHeight, column - fieldWidth_, kRowHeight);
    }
}

} // namespace sfizz2
