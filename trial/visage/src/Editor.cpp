// SPDX-License-Identifier: BSD-2-Clause
#include "Editor.h"
#include "Parameters.h"
#include "embedded/trial_resources.h"
#include <visage/app.h>
#include <visage/graphics.h>
#include <visage/ui.h>
#include <visage/widgets.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace trial {
namespace {

using visage::Canvas;
using visage::Font;
using visage::MouseEvent;

// Colors and sizes come from the "sfizz UI design spec" document.
constexpr unsigned kBackground = 0xff171e1a;
constexpr unsigned kSeparator = 0xff2d3932;
constexpr unsigned kText = 0xffe3ebe5;
constexpr unsigned kLabel = 0xffc5d0c8;
constexpr unsigned kIcon = 0xff93a398;
constexpr unsigned kSecondary = 0xff9aaa9f;
constexpr unsigned kAccent = 0xff9accab;
constexpr unsigned kIconHover = 0xff26322b;
constexpr unsigned kPopup = 0xff22302a;
constexpr unsigned kPopupBorder = 0xff3f5247;
constexpr unsigned kOptionHover = 0xff31443a;
constexpr unsigned kTrack = 0xff2c3932;
constexpr unsigned kFillStart = 0xff355a45;
constexpr unsigned kFillEnd = 0xff8fcaa5;
constexpr unsigned kHandle = 0xffe6f6eb;
constexpr unsigned kDefaultMark = 0xff71887a;
constexpr unsigned kHoverValue = 0xff9fdcb5;
constexpr unsigned kKeyboardBackground = 0xff101512;
constexpr unsigned kWhiteKey = 0xffdfe7e0;
constexpr unsigned kWhiteUnused = 0xff313c35;
constexpr unsigned kBlackKey = 0xff19211c;
constexpr unsigned kBlackUnused = 0xff1a211d;
constexpr unsigned kPressedKey = 0xff9accab;

constexpr float kWidth = 775.0f;
constexpr float kHeight = 515.0f;
constexpr float kMinWidth = 600.0f;
constexpr float kMinHeight = 400.0f;
constexpr float kTitleHeight = 48.0f;
constexpr float kOutputHeight = 40.0f;
constexpr float kKeyboardHeight = 76.0f;
constexpr float kPadding = 20.0f;

Font regular(float size, float dpi) { return Font(size, resources::IBMPlexSans_Regular_ttf, dpi); }
Font medium(float size, float dpi) { return Font(size, resources::IBMPlexSans_Medium_ttf, dpi); }
Font semiBold(float size, float dpi) { return Font(size, resources::IBMPlexSans_SemiBold_ttf, dpi); }

std::string format(const char* pattern, float value)
{
    char text[32];
    std::snprintf(text, sizeof(text), pattern, value);
    return text;
}

std::string valueText(int index, float value, bool withUnit)
{
    const ParamInfo& info = kParams[index];
    switch (info.kind) {
    case ParamKind::Decibel:
        return format(withUnit ? "%.1f dB" : "%.1f", value);
    case ParamKind::Pan:
        if (!withUnit)
            return format("%.0f", value);
        if (std::round(value) == 0.0f)
            return "Center";
        return format(value < 0.0f ? "%.0f%% L" : "%.0f%% R", std::abs(value));
    default:
        return format("%.0f", value);
    }
}

class Slider : public visage::Frame {
public:
    Slider(EditorHost& host, int index, float labelWidth, float valueWidth)
        : host_(host), index_(index), labelWidth_(labelWidth), valueWidth_(valueWidth)
    {
        value_ = host.param(index);
    }

    std::function<void(Slider&)> onEditValue;

    int index() const { return index_; }
    float value() const { return value_; }

    void refresh()
    {
        const float value = host_.param(index_);
        if (!dragging_ && value != value_) {
            value_ = value;
            redraw();
        }
    }

    // One complete edit, as when typing a value
    void commit(float value)
    {
        host_.beginEdit(index_);
        change(value);
        host_.endEdit(index_);
    }

    void draw(Canvas& canvas) override
    {
        const ParamInfo& info = kParams[index_];
        const float h = height();
        const float left = trackLeft();
        const float w = trackWidth();
        const float top = std::round(h * 0.5f) - 2.0f;
        const float position = left + w * normalize(value_);

        canvas.setColor(kLabel);
        canvas.text(info.name, regular(13, dpiScale()), Font::kRight, 0, 0, labelWidth_ - 12, h);

        canvas.setColor(kTrack);
        canvas.fill(left, top, w, 4);

        const float origin = info.kind == ParamKind::Pan ? left + w * 0.5f : left;
        const float fillLeft = std::min(origin, position);
        const float fillWidth = std::abs(position - origin);
        if (fillWidth > 0.5f) {
            const bool reversed = position < origin;
            canvas.setColor(visage::Brush::horizontal(
                visage::Color(reversed ? kFillEnd : kFillStart), visage::Color(reversed ? kFillStart : kFillEnd)));
            canvas.fill(fillLeft, top, fillWidth, 4);
        }

        const bool active = hovered_ || dragging_;
        if (active) {
            canvas.setColor(kDefaultMark);
            canvas.fill(left + w * normalize(info.def) - 1, top + 8, 2, 3);
        }

        const float handle = active ? 18.0f : 14.0f;
        const float handleTop = top + 2 - handle * 0.5f;
        canvas.setColor(kBackground);
        canvas.fill(position - 4, handleTop, 8, handle);
        canvas.setColor(active ? 0xffffffff : kHandle);
        canvas.fill(position - 2, handleTop, 4, handle);

        canvas.setColor(active ? kHoverValue : kText);
        canvas.text(valueText(index_, value_, true), medium(13, dpiScale()), Font::kLeft,
            left + w + 12, 0, valueWidth_ - 12, h);
    }

    void mouseEnter(const MouseEvent&) override
    {
        hovered_ = true;
        redraw();
    }

    void mouseExit(const MouseEvent&) override
    {
        hovered_ = false;
        redraw();
    }

    void mouseDown(const MouseEvent& e) override
    {
        if (e.shouldTriggerPopup()) {
            if (onEditValue)
                onEditValue(*this);
            return;
        }
        if (!e.isLeftButton())
            return;

        dragging_ = true;
        host_.beginEdit(index_);
        if (e.repeatClickCount() == 2) {
            change(kParams[index_].def);
            dragReady_ = false;
        }
        else {
            dragReady_ = true;
            drag(e);
        }
    }

    void mouseDrag(const MouseEvent& e) override
    {
        if (dragging_ && dragReady_)
            drag(e);
    }

    void mouseUp(const MouseEvent&) override
    {
        if (!dragging_)
            return;
        dragging_ = false;
        host_.endEdit(index_);
        redraw();
    }

    bool mouseWheel(const MouseEvent& e) override
    {
        const ParamInfo& info = kParams[index_];
        commit(value_ + e.precise_wheel_delta_y * (info.max - info.min) * 0.01f);
        return true;
    }

private:
    float trackLeft() const { return labelWidth_; }
    float trackWidth() const { return std::max(10.0f, width() - labelWidth_ - valueWidth_); }

    float normalize(float value) const
    {
        const ParamInfo& info = kParams[index_];
        return (value - info.min) / (info.max - info.min);
    }

    void drag(const MouseEvent& e)
    {
        const ParamInfo& info = kParams[index_];
        const float position = (e.relativeTo(this).position.x - trackLeft()) / trackWidth();
        change(info.min + position * (info.max - info.min));
    }

    void change(float value)
    {
        const ParamInfo& info = kParams[index_];
        value_ = std::clamp(value, info.min, info.max);
        host_.setParam(index_, value_);
        redraw();
    }

    EditorHost& host_;
    const int index_;
    const float labelWidth_;
    const float valueWidth_;
    float value_ = 0.0f;
    bool hovered_ = false;
    bool dragging_ = false;
    bool dragReady_ = false;
};

class IconButton : public visage::Frame {
public:
    explicit IconButton(const char* svgPath) { path_.loadCommands(visage::Path::parseSvgPath(svgPath)); }

    std::function<void()> onClick;

    void draw(Canvas& canvas) override
    {
        if (hovered_) {
            canvas.setColor(kIconHover);
            canvas.fill(0, 0, width(), height());
        }
        canvas.setColor(kIcon);
        canvas.stroke(path_, (width() - 16) * 0.5f, (height() - 16) * 0.5f, 16, 16, 1.3f);
    }

    void mouseEnter(const MouseEvent&) override { setHovered(true); }
    void mouseExit(const MouseEvent&) override { setHovered(false); }
    void mouseDown(const MouseEvent& e) override
    {
        if (e.isLeftButton() && onClick)
            onClick();
    }

private:
    void setHovered(bool hovered)
    {
        hovered_ = hovered;
        redraw();
    }

    visage::Path path_;
    bool hovered_ = false;
};

class TitleBar : public visage::Frame {
public:
    explicit TitleBar(EditorHost& host) : host_(host)
    {
        addChild(previous_);
        addChild(next_);
        previous_.onClick = [this] { step(-1); };
        next_.onClick = [this] { step(1); };
        instrument_ = current();
    }

    void refresh()
    {
        if (current() != instrument_) {
            instrument_ = current();
            droppedFile_.clear();
            redraw();
        }
    }

    void setDroppedFile(const std::string& path)
    {
        droppedFile_ = path.substr(path.find_last_of("/\\") + 1);
        redraw();
    }

    void resized() override
    {
        previous_.setBounds(94, 10, 26, 28);
        next_.setBounds(120, 10, 26, 28);
    }

    void draw(Canvas& canvas) override
    {
        const float h = height();
        canvas.setColor(0xffffffff);
        canvas.image(resources::logo_png, kPadding, 11, 53, 26);

        if (nameHovered_) {
            canvas.setColor(kIconHover);
            canvas.fill(kNameLeft - 8, 10, nameWidth() + 34, 28);
        }
        canvas.setColor(kText);
        canvas.text(name(), semiBold(15, dpiScale()), Font::kLeft, kNameLeft, 0, 200, h);
        canvas.setColor(kIcon);
        canvas.triangleDown(kNameLeft + nameWidth() + 8, h * 0.5f - 2, 8);

        canvas.setColor(kSecondary);
        canvas.text(droppedFile_.empty() ? "Visage trial, built-in sounds" : "Dropped file (not loaded): " + droppedFile_,
            regular(12, dpiScale()), Font::kRight, width() * 0.4f, 0, width() * 0.6f - kPadding, h);

        canvas.setColor(kSeparator);
        canvas.fill(0, h - 1, width(), 1);
    }

    void mouseMove(const MouseEvent& e) override { setNameHovered(overName(e)); }
    void mouseExit(const MouseEvent&) override { setNameHovered(false); }

    void mouseDown(const MouseEvent& e) override
    {
        if (!overName(e) || !e.isLeftButton())
            return;

        visage::PopupMenu menu;
        menu.withFont(regular(12, dpiScale()));
        for (int i = 0; i < static_cast<int>(kInstruments.size()); ++i)
            menu.addOption(i, kInstruments[i]).select(i == current());
        menu.onSelection() += [this](int id) { choose(id); };
        menu.show(this, { kNameLeft - 8, 42 });
    }

private:
    static constexpr float kNameLeft = 160.0f;

    std::string name() const { return kInstruments[instrument_]; }
    float nameWidth() const
    {
        const visage::String text = name();
        return semiBold(15, dpiScale()).stringWidth(text.toUtf32());
    }
    int current() { return std::clamp(static_cast<int>(std::lround(host_.param(kInstrument))), 0, 3); }

    bool overName(const MouseEvent& e) const
    {
        const auto p = e.relativeTo(this).position;
        return p.x >= kNameLeft - 8 && p.x < kNameLeft + nameWidth() + 26 && p.y >= 10 && p.y < 38;
    }

    void setNameHovered(bool hovered)
    {
        if (hovered != nameHovered_) {
            nameHovered_ = hovered;
            redraw();
        }
    }

    void step(int delta) { choose((current() + delta + 4) % 4); }

    void choose(int instrument)
    {
        host_.beginEdit(kInstrument);
        host_.setParam(kInstrument, static_cast<float>(instrument));
        host_.endEdit(kInstrument);
        instrument_ = instrument;
        droppedFile_.clear();
        redraw();
    }

    EditorHost& host_;
    IconButton previous_ { "M10 3.5L5.5 8l4.5 4.5" };
    IconButton next_ { "M6 3.5L10.5 8 6 12.5" };
    int instrument_ = 0;
    bool nameHovered_ = false;
    std::string droppedFile_;
};

// Voice count and level meters
class Status : public visage::Frame {
public:
    explicit Status(EditorHost& host) : host_(host) { }

    void refresh()
    {
        const int voices = host_.voices();
        const float left = host_.level(0);
        const float right = host_.level(1);
        if (voices != voices_ || left != levels_[0] || right != levels_[1]) {
            voices_ = voices;
            levels_[0] = left;
            levels_[1] = right;
            redraw();
        }
    }

    void draw(Canvas& canvas) override
    {
        canvas.setColor(kSecondary);
        canvas.text(std::to_string(voices_) + " voices", regular(12, dpiScale()), Font::kRight, 0, 0,
            width() - 106, height());
        for (int i = 0; i < 2; ++i) {
            const float y = height() * 0.5f - 6 + i * 7;
            const float db = 20.0f * std::log10(std::max(levels_[i], 1e-5f));
            canvas.setColor(kSeparator);
            canvas.fill(width() - 90, y, 90, 4);
            canvas.setColor(kAccent);
            canvas.fill(width() - 90, y, 90 * std::clamp(1.0f + db / 60.0f, 0.0f, 1.0f), 4);
        }
    }

private:
    EditorHost& host_;
    int voices_ = 0;
    float levels_[2] {};
};

class Keyboard : public visage::Frame {
public:
    explicit Keyboard(EditorHost& host) : host_(host) { }

    void draw(Canvas& canvas) override
    {
        canvas.setColor(kKeyboardBackground);
        canvas.fill(0, 0, width(), height());

        for (int key = kFirstKey; key < kLastKey; ++key) {
            if (isBlack(key))
                continue;
            canvas.setColor(key == pressed_ ? kPressedKey : kWhiteKey);
            canvas.fill(keyLeft(key) + 0.5f, kTop, whiteWidth() - 1, height() - kTop);
            if (key % 12 == 0) {
                canvas.setColor(0xff66746b);
                canvas.text(std::to_string(key / 12 - 1), regular(9, dpiScale()), Font::kTop,
                    keyLeft(key) - 2, kTop + 6, whiteWidth(), 12);
            }
        }
        for (int key = kFirstKey; key < kLastKey; ++key) {
            if (!isBlack(key))
                continue;
            canvas.setColor(key == pressed_ ? kPressedKey : kBlackKey);
            canvas.fill(keyLeft(key), kTop, blackWidth(), blackHeight());
        }
    }

    void mouseDown(const MouseEvent& e) override
    {
        if (e.isLeftButton())
            press(e);
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if (pressed_ >= 0)
            press(e);
    }
    void mouseUp(const MouseEvent&) override { release(); }

    void release()
    {
        if (pressed_ < 0)
            return;
        host_.note(pressed_, 0.0f);
        pressed_ = -1;
        redraw();
    }

private:
    static constexpr int kFirstKey = 12;
    static constexpr int kLastKey = 120;
    static constexpr float kTop = 4.0f;

    static bool isBlack(int key)
    {
        const int n = key % 12;
        return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
    }

    float whiteWidth() const { return width() / 63.0f; }
    float blackWidth() const { return whiteWidth() * 0.6f; }
    float blackHeight() const { return (height() - kTop) * 44.0f / 72.0f; }

    float keyLeft(int key) const
    {
        static constexpr int kWhitesBefore[12] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
        const int whites = (key - kFirstKey) / 12 * 7 + kWhitesBefore[key % 12];
        return whites * whiteWidth() - (isBlack(key) ? blackWidth() * 0.5f : 0.0f);
    }

    int keyAt(float x, float y) const
    {
        for (int black = 1; black >= 0; --black) {
            if (black && y > kTop + blackHeight())
                continue;
            for (int key = kFirstKey; key < kLastKey; ++key) {
                const float left = keyLeft(key);
                if (isBlack(key) == (black == 1) && x >= left && x < left + (black ? blackWidth() : whiteWidth()))
                    return key;
            }
        }
        return -1;
    }

    void press(const MouseEvent& e)
    {
        const auto p = e.relativeTo(this).position;
        const int key = keyAt(p.x, std::clamp(p.y, 0.0f, height()));
        if (key == pressed_)
            return;
        release();
        if (key < 0)
            return;
        const float keyHeight = isBlack(key) ? blackHeight() : height() - kTop;
        pressed_ = key;
        host_.note(key, std::clamp((p.y - kTop) / keyHeight, 0.1f, 1.0f));
        redraw();
    }

    EditorHost& host_;
    int pressed_ = -1;
};

// Popup to type an exact value
class ValuePopup : public visage::Frame {
public:
    ValuePopup()
    {
        addChild(text_);
        text_.setJustification(Font::kLeft);
        text_.setMultiLine(false);
        text_.setSelectOnFocus(true);
        text_.setMargin(8, 0);
        text_.onEnterKey() += [this] { close(true); };
        text_.onEscapeKey() += [this] { close(false); };
        text_.onFocusChange() += [this](bool focused, bool) {
            if (!focused)
                close(true);
        };
    }

    void open(Slider& slider)
    {
        slider_ = &slider;
        text_.setFont(regular(13, dpiScale()));
        text_.setText(valueText(slider.index(), slider.value(), false));
        setVisible(true);
        text_.requestKeyboardFocus();
        text_.selectAll();
        redraw();
    }

    void close(bool apply)
    {
        if (!isVisible())
            return;
        setVisible(false);
        const std::string typed = text_.text().toUtf8();
        char* end = nullptr;
        const float value = std::strtof(typed.c_str(), &end);
        if (apply && slider_ && end != typed.c_str())
            slider_->commit(value);
        slider_ = nullptr;
    }

    void resized() override { text_.setBounds(8, 8, width() - 16, height() - 16); }

    void draw(Canvas& canvas) override
    {
        canvas.setColor(kPopup);
        canvas.fill(0, 0, width(), height());
        canvas.setColor(kPopupBorder);
        canvas.rectangleBorder(0, 0, width(), height(), 1);
    }

private:
    visage::TextEditor text_;
    Slider* slider_ = nullptr;
};

class Root : public visage::Frame, private visage::EventTimer {
public:
    explicit Root(EditorHost& host)
        : title_(host), volume_(host, kVolume, 56, 64), pan_(host, kPan, 34, 58), status_(host), keyboard_(host)
    {
        addChild(title_);
        addChild(volume_);
        addChild(pan_);
        addChild(status_);
        for (int i = 0; i < kNumControls; ++i) {
            controls_.push_back(std::make_unique<Slider>(host, kFirstControl + i, 84.0f, 48.0f));
            addChild(controls_.back().get());
        }
        addChild(keyboard_);
        addChild(popup_, false);
        popup_.setOnTop(true);

        for (Slider* slider : sliders())
            slider->onEditValue = [this](Slider& s) { editValue(s); };

        using visage::PopupMenu;
        using visage::TextEditor;
        palette_.setColor(PopupMenu::PopupMenuBackground, visage::Color(kPopup));
        palette_.setColor(PopupMenu::PopupMenuBorder, visage::Color(kPopupBorder));
        palette_.setColor(PopupMenu::PopupMenuText, visage::Color(kText));
        palette_.setColor(PopupMenu::PopupMenuSelection, visage::Color(kOptionHover));
        palette_.setColor(PopupMenu::PopupMenuSelectionText, visage::Color(kText));
        palette_.setValue(PopupMenu::PopupOptionHeight, 26.0f);
        palette_.setValue(PopupMenu::PopupMinWidth, 170.0f);
        palette_.setValue(PopupMenu::PopupFontSize, 12.0f);
        palette_.setValue(PopupMenu::PopupRounding, 0.0f);
        palette_.setValue(PopupMenu::PopupVerticalPadding, 4.0f);
        palette_.setColor(TextEditor::TextEditorBackground, visage::Color(kBackground));
        palette_.setColor(TextEditor::TextEditorBorder, visage::Color(kAccent));
        palette_.setColor(TextEditor::TextEditorText, visage::Color(kText));
        palette_.setColor(TextEditor::TextEditorCaret, visage::Color(kText));
        palette_.setColor(TextEditor::TextEditorSelection, visage::Color(kPopupBorder));
        palette_.setValue(TextEditor::TextEditorRounding, 0.0f);
        setPalette(&palette_);

        startTimer(33);
    }

    ~Root() override { keyboard_.release(); }

    void draw(Canvas& canvas) override
    {
        canvas.setColor(kBackground);
        canvas.fill(0, 0, width(), height());
        canvas.setColor(kSeparator);
        canvas.fill(0, kTitleHeight + kOutputHeight - 1, width(), 1);
    }

    void resized() override
    {
        popup_.close(true);
        const float w = width();
        title_.setBounds(0, 0, w, kTitleHeight);
        volume_.setBounds(kPadding, kTitleHeight + 5, 209, 30);
        pan_.setBounds(kPadding + 231, kTitleHeight + 5, 172, 30);
        status_.setBounds(kPadding + 425, kTitleHeight, std::max(110.0f, w - 445 - kPadding), kOutputHeight - 1);
        keyboard_.setBounds(0, height() - kKeyboardHeight, w, kKeyboardHeight);

        // Two columns of 42 px rows, which spread out in a taller window
        const float top = kTitleHeight + kOutputHeight;
        const float available = height() - kKeyboardHeight - top;
        const float row = std::clamp(available / 6.0f, 24.0f, std::max(42.0f, 42.0f * height() / kHeight));
        const float offset = top + std::max(0.0f, (available - row * 6.0f) * 0.5f);
        const float column = (w - 2 * kPadding - 40) * 0.5f;
        for (int i = 0; i < kNumControls; ++i)
            controls_[i]->setBounds(kPadding + (i % 2) * (column + 40), offset + (i / 2) * row, column, row);
    }

    bool receivesDragDropFiles() override { return true; }
    std::string dragDropFileExtensionRegex() override { return ".*\\.[sS][fF][zZ]|\\.?[sS][fF][zZ]"; }
    void dropFiles(const std::vector<std::string>& paths) override
    {
        if (!paths.empty())
            title_.setDroppedFile(paths.front());
    }

private:
    std::vector<Slider*> sliders()
    {
        std::vector<Slider*> all { &volume_, &pan_ };
        for (auto& control : controls_)
            all.push_back(control.get());
        return all;
    }

    void timerCallback() override
    {
        title_.refresh();
        status_.refresh();
        for (Slider* slider : sliders())
            slider->refresh();
    }

    void editValue(Slider& slider)
    {
        popup_.close(true);
        const float w = 96;
        const float h = 42;
        const bool below = slider.bottom() + h < height() - kKeyboardHeight;
        popup_.setBounds(std::min(slider.right() - w + 8, width() - w), below ? slider.bottom() - 4 : slider.y() - h + 4, w, h);
        popup_.open(slider);
    }

    visage::Palette palette_;
    TitleBar title_;
    Slider volume_;
    Slider pan_;
    Status status_;
    std::vector<std::unique_ptr<Slider>> controls_;
    Keyboard keyboard_;
    ValuePopup popup_;
};

} // namespace

struct Editor::Impl {
    explicit Impl(EditorHost& host) : root(host) { }
    visage::ApplicationWindow window;
    Root root;
};

bool Editor::supported()
{
#ifdef __linux__
    visage::Renderer& renderer = visage::Renderer::instance();
    if (!renderer.initialized())
        renderer.initializeWindowless();
    return renderer.supported();
#else
    return true;
#endif
}

Editor::Editor(EditorHost& host) : impl_(std::make_unique<Impl>(host))
{
    visage::ApplicationWindow& window = impl_->window;
    window.addChild(impl_->root);
    window.onResize() += [this] {
        impl_->root.setBounds(0, 0, impl_->window.width(), impl_->window.height());
    };
    window.setMinimumDimensions(kMinWidth, kMinHeight);
    window.setWindowDimensions(visage::Dimension(kWidth), visage::Dimension(kHeight));
    window.onWindowContentsResized() += [this] {
        if (onResizeRequest)
            onResizeRequest();
    };
}

Editor::~Editor()
{
    impl_->window.close();
}

bool Editor::attach(void* parent)
{
    impl_->window.show(parent);
    return impl_->window.window() != nullptr;
}

void Editor::setSize(uint32_t width, uint32_t height)
{
#ifdef __APPLE__
    impl_->window.setWindowDimensionsFromHost(static_cast<int>(width), static_cast<int>(height));
#else
    impl_->window.setNativeWindowDimensionsFromHost(static_cast<int>(width), static_cast<int>(height));
#endif
}

void Editor::adjustSize(uint32_t& width, uint32_t& height) const
{
#ifdef __APPLE__
    // Visage would apply the minimum in pixels, while these are points
    width = std::max(width, static_cast<uint32_t>(kMinWidth));
    height = std::max(height, static_cast<uint32_t>(kMinHeight));
#else
    impl_->window.adjustWindowDimensions(&width, &height, true, true);
#endif
}

uint32_t Editor::width() const
{
#ifdef __APPLE__
    return static_cast<uint32_t>(impl_->window.width());
#else
    return static_cast<uint32_t>(impl_->window.nativeWidth());
#endif
}

uint32_t Editor::height() const
{
#ifdef __APPLE__
    return static_cast<uint32_t>(impl_->window.height());
#else
    return static_cast<uint32_t>(impl_->window.nativeHeight());
#endif
}

void* Editor::nativeWindow() const
{
    return impl_->window.window() ? impl_->window.window()->nativeHandle() : nullptr;
}

int Editor::fileDescriptor() const
{
    return impl_->window.window() ? impl_->window.window()->posixFd() : -1;
}

void Editor::processEvents()
{
    if (impl_->window.window())
        impl_->window.window()->processPluginFdEvents();
}

} // namespace trial
