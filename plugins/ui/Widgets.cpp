// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Widgets.h"
#include "embedded/sfizz2_resources.h"
#include <algorithm>
#include <cmath>

namespace sfizz2 {

using visage::Font;

const Icon kIconPrevious { "M10 3.5L5.5 8l4.5 4.5", 16 };
const Icon kIconNext { "M6 3.5L10.5 8 6 12.5", 16 };
const Icon kIconMore { "M3.2 8h0.1M7.95 8h0.1M12.7 8h0.1", 16, 2.2f };
const Icon kIconFolder { "M1.5 13V3h4.6l1.7 2.3h6.7V13z", 16 };
const Icon kIconInfo { "M8 1.7a6.3 6.3 0 1 0 0 12.6a6.3 6.3 0 1 0 0-12.6M8 7.2v4M8 4.6v0.3", 16 };
const Icon kIconWarning { "M8 2L14.5 13.5H1.5ZM8 6.2v3.6M8 11.6v0.3", 16 };
const Icon kIconControls { "M1.5 5.5h7.2M13.3 5.5h3.2M11 2.7v5.6M1.5 12.5h3.2M9.3 12.5h7.2M7 9.7v5.6", 18 };
const Icon kIconSettings { "M7.76 3.85L7.86 1.79L10.14 1.79L10.24 3.85L11.77 4.48L13.29 3.09L14.91 4.71L13.52 6.23L14.15 7.76L16.21 7.86L16.21 10.14L14.15 10.24L13.52 11.77L14.91 13.29L13.29 14.91L11.77 13.52L10.24 14.15L10.14 16.21L7.86 16.21L7.76 14.15L6.23 13.52L4.71 14.91L3.09 13.29L4.48 11.77L3.85 10.24L1.79 10.14L1.79 7.86L3.85 7.76L4.48 6.23L3.09 4.71L4.71 3.09L6.23 4.48ZM11.4 9a2.4 2.4 0 1 1-4.8 0a2.4 2.4 0 1 1 4.8 0Z", 18 };
const Icon kIconDevices { "M2 6.8v4.4h2.8L8.6 14.4V3.6L4.8 6.8zM11.4 6.4a3.6 3.6 0 0 1 0 5.2M13.7 4.1a6.9 6.9 0 0 1 0 9.8", 18 };
const Icon kIconStop { "M3 3h10v10H3z", 16 };
const Icon kIconCheck { "M2 6.3l2.6 2.6L10 3.4", 12 };
const Icon kIconDown { "M1 3.2l4 4 4-4", 10 };
const Icon kIconUp { "M4 10l4-4 4 4", 16 };
const Icon kIconLess { "M4 6l4 4 4-4", 16 };
const Icon kIconReset { "M2.4 4.65A3.9 3.9 0 1 1 2.1 6.75M2.25 1.95v2.85h2.85", 12 };
const Icon kIconCross { "M2 2l6 6M8 2l-6 6", 10 };

Font font(Weight weight, float size, float scale)
{
    switch (weight) {
    case Weight::Medium:
        return Font(size, resources::IBMPlexSans_Medium_ttf, scale);
    case Weight::SemiBold:
        return Font(size, resources::IBMPlexSans_SemiBold_ttf, scale);
    default:
        return Font(size, resources::IBMPlexSans_Regular_ttf, scale);
    }
}

float textWidth(const std::string& text, const Font& font)
{
    return font.stringWidth(visage::String(text).toUtf32());
}

std::string elide(const std::string& text, const Font& font, float width)
{
    const std::u32string characters = visage::String(text).toUtf32();
    if (characters.empty() || font.stringWidth(characters) <= width)
        return text;
    const auto beginning = [&characters](size_t count) {
        while (count > 0 && characters[count - 1] == U' ')
            --count;
        return characters.substr(0, count) + U'\u2026';
    };
    size_t fitting = 0, tooMany = characters.size();
    while (fitting + 1 < tooMany) {
        const size_t middle = (fitting + tooMany) / 2;
        (font.stringWidth(beginning(middle)) <= width ? fitting : tooMany) = middle;
    }
    return visage::String(beginning(fitting)).toUtf8();
}

std::vector<std::string> wrap(const std::string& text, const Font& font, float width)
{
    std::vector<std::string> lines;
    const std::u32string characters = visage::String(text).toUtf32();
    size_t start = 0;
    while (start < characters.size()) {
        const int fit = font.widthOverflowIndex(characters.data() + start, static_cast<int>(characters.size() - start), width);
        size_t end = start + static_cast<size_t>(std::max(1, fit)); // at least one character
        if (end < characters.size() && characters[end] != U' ') {
            const size_t space = characters.rfind(U' ', end - 1); // where the last word which fits ends
            if (space != std::u32string::npos && space > start)
                end = space;
        }
        lines.push_back(visage::String(characters.substr(start, end - start)).toUtf8());
        start = end;
        while (start < characters.size() && characters[start] == U' ')
            ++start;
    }
    return lines;
}

const char* pitchClassName(int key)
{
    static constexpr const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[key % 12];
}

std::string noteName(int key)
{
    return pitchClassName(key) + std::to_string(key / 12 - 1);
}

// The functions of C follow the language which the host sets, and those of C++
// are recent for the numbers with a point.
std::string decimal(double number, int decimals)
{
    long long unit = 1;
    for (int i = 0; i < decimals; ++i)
        unit *= 10;
    const long long rounded = std::llround(std::abs(number) * static_cast<double>(unit));
    std::string text = std::to_string(rounded / unit);
    if (decimals > 0) {
        const std::string fraction = std::to_string(rounded % unit);
        text += '.' + std::string(static_cast<size_t>(decimals) - fraction.size(), '0') + fraction;
    }
    return number < 0.0 && rounded != 0 ? '-' + text : text;
}

std::string grouped(unsigned number)
{
    std::string text = std::to_string(number);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3)
        text.insert(static_cast<size_t>(i), ",");
    return text;
}

// --- Widget

Widget::~Widget()
{
    if (context_.hovered == this)
        context_.hovered = nullptr;
}

void Widget::place(float x, float y, float width, float height)
{
    const float zoom = context_.zoom;
    setBounds(x * zoom, y * zoom, std::max(0.0f, width) * zoom, std::max(0.0f, height) * zoom);
}

Point Widget::origin() const
{
    const Point position = positionInWindow();
    return { position.x / context_.zoom, position.y / context_.zoom };
}

Point Widget::at(const MouseEvent& event) const
{
    const Point position = event.relativeTo(this).position;
    return { position.x / context_.zoom, position.y / context_.zoom };
}

void Widget::draw(Canvas& canvas)
{
    Canvas::State* state = canvas.state();
    const float scale = state->scale;
    state->scale *= context_.zoom;
    paint(canvas);
    canvas.state()->scale = scale;
}

void Widget::mouseEnter(const MouseEvent& event)
{
    hovered_ = true;
    context_.hovered = this;
    context_.hoveredSince = visage::time::milliseconds();
    hoverMoved(at(event));
    hoverChanged();
    redraw();
}

void Widget::mouseExit(const MouseEvent&)
{
    hovered_ = false;
    if (context_.hovered == this)
        context_.hovered = nullptr;
    hoverChanged();
    redraw();
}

void Widget::mouseMove(const MouseEvent& event)
{
    hoverMoved(at(event));
}

void Widget::drawText(Canvas& canvas, const std::string& text, Weight weight, float size, Align align,
    float x, float y, float width, float height)
{
    // Characters are only sharp when they start on a pixel, which is not the case
    // of a text aligned to the right or centered
    const float scale = canvas.state()->scale;
    const Font textFont = font(weight, size, scale);
    const float free = width - textWidth(text, textFont);
    const float start = x + (align == Align::kLeft ? 0.0f : align == Align::kRight ? free
                                                                                   : free * 0.5f);
    const auto snap = [scale](float position) { return std::round(position * scale) / scale; };
    canvas.text(text, textFont, align, x + snap(start) - start, snap(y), width, height);
}

void Widget::drawElidedText(Canvas& canvas, const std::string& text, Weight weight, float size, Align align,
    float x, float y, float width, float height)
{
    drawText(canvas, elide(text, font(weight, size, canvas.state()->scale), width), weight, size, align, x, y, width, height);
}

void Widget::paintPopupBox(Canvas& canvas) const
{
    canvas.setColor(theme().popupBorder);
    canvas.fill(0, 0, w(), h());
    canvas.setColor(theme().popup);
    canvas.fill(1, 1, w() - 2, h() - 2);
}

void Widget::drawIcon(Canvas& canvas, const Icon& icon, float x, float y, float thickness) const
{
    visage::Path path;
    path.loadCommands(visage::Path::parseSvgPath(icon.path));
    canvas.stroke(path, x - icon.size * 0.5f, y - icon.size * 0.5f, icon.size, icon.size, thickness);
}

// --- Scroller

void Scroller::setSizes(float content, float view)
{
    content_ = content;
    view_ = view;
    moveTo(position_);
}

void Scroller::moveTo(float position)
{
    position_ = std::clamp(position, 0.0f, std::max(0.0f, content_ - view_));
}

void Scroller::show(float top, float bottom)
{
    if (top < position_)
        moveTo(top);
    else if (bottom > position_ + view_)
        moveTo(bottom - view_);
}

float Scroller::barHeight() const
{
    return std::max(20.0f, view_ * view_ / content_);
}

bool Scroller::scroll(float distance)
{
    const float previous = position_;
    moveTo(position_ + distance);
    return position_ != previous;
}

bool Scroller::wheel(const MouseEvent& event)
{
    return scroll(event.precise_wheel_delta_y * -60.0f);
}

bool Scroller::press(Point point, float right)
{
    if (!needed() || point.x < right - 10.0f)
        return false;
    const float top = position_ / (content_ - view_) * (view_ - barHeight());
    dragged_ = true;
    dragOffset_ = point.y >= top && point.y < top + barHeight() ? point.y - top : barHeight() * 0.5f;
    drag(point);
    return true;
}

bool Scroller::drag(Point point)
{
    const float free = view_ - barHeight();
    if (dragged_ && free > 0.0f)
        moveTo((point.y - dragOffset_) / free * (content_ - view_));
    return dragged_;
}

void Scroller::paint(Canvas& canvas, const Theme& theme, float right) const
{
    if (!needed())
        return;
    canvas.setColor(theme.scrollBar);
    canvas.fill(right - 6.0f, position_ / (content_ - view_) * (view_ - barHeight()), 4.0f, barHeight());
}

// --- ScrolledWidget

void ScrolledWidget::mouseDown(const MouseEvent& event)
{
    if (scroller_.press(at(event), w())) {
        layout();
        redraw();
    }
}

void ScrolledWidget::mouseDrag(const MouseEvent& event)
{
    if (scroller_.drag(at(event))) {
        layout();
        redraw();
    }
}

bool ScrolledWidget::mouseWheel(const MouseEvent& event)
{
    if (!scroller_.wheel(event))
        return false;
    layout();
    redraw();
    return true;
}

// --- IconButton

void IconButton::paint(Canvas& canvas)
{
    if (hovered()) {
        canvas.setColor(theme().iconHovered);
        canvas.fill(0, 0, w(), h());
    }
    canvas.setColor(dimmed_ ? theme().fieldHovered : theme().icon);
    drawIcon(canvas, icon_, w() * 0.5f, h() * 0.5f, icon_.thickness);
}

void IconButton::setDimmed(bool dimmed)
{
    if (dimmed != dimmed_)
        redraw();
    dimmed_ = dimmed;
}

void IconButton::mouseDown(const MouseEvent& event)
{
    if (event.isLeftButton())
        action_();
}

// --- TextButton

TextButton::TextButton(Context& context, std::string text, float size, std::function<void()> action)
    : Widget(context)
    , text_(std::move(text))
    , size_(size)
    , action_(std::move(action))
{
}

bool TextButton::setText(const std::string& text)
{
    if (text == text_)
        return false;
    text_ = text;
    redraw();
    return true;
}

float TextButton::preferredWidth() const
{
    return std::ceil(textWidth(text_, font(Weight::Regular, size_, 2.0f))) + 2.0f * (size_ + 3.0f);
}

void TextButton::paint(Canvas& canvas)
{
    canvas.setColor(hovered() ? theme().fieldHovered : theme().field);
    canvas.fill(0, 0, w(), h());
    canvas.setColor(theme().text);
    drawText(canvas, text_, Weight::Regular, size_, Align::kCenter, 0, 0, w(), h());
}

void TextButton::mouseDown(const MouseEvent& event)
{
    if (event.isLeftButton())
        action_();
}

// --- Overlay

Overlay::Overlay(Context& context)
    : Widget(context)
{
    setOnTop(true);
    setAcceptsKeystrokes(true);
}

void Overlay::open(std::unique_ptr<Popup> popup, float x, float y, float width, float height)
{
    close();
    context_.hovered = nullptr;
    popup_ = std::move(popup);
    popup_->setAcceptsKeystrokes(true);
    setVisible(true);
    addChild(popup_.get());
    popup_->place(std::clamp(x, 0.0f, std::max(0.0f, w() - width)), std::clamp(y, 0.0f, std::max(0.0f, h() - height)), width, height);
    popup_->opened();
    redraw();
}

void Overlay::openAt(std::unique_ptr<Popup> popup, const Widget& anchor, float width, float height,
    bool alignRight, bool above)
{
    constexpr float gap = 3.0f;
    const Point origin = anchor.origin();
    const float below = origin.y + anchor.h() + gap;
    if (below + height > h())
        above = true;
    if (origin.y - gap - height < 0.0f)
        above = false;
    open(std::move(popup), alignRight ? origin.x + anchor.w() - width : origin.x,
        above ? origin.y - gap - height : below, width, height);
}

void Overlay::resizePopup(float height)
{
    if (!popup_)
        return;
    height = std::min(height, h());
    popup_->place(popup_->origin().x, std::min(popup_->origin().y, h() - height), popup_->w(), height);
    redraw(); // the shadow
}

void Overlay::close(bool cancelled)
{
    if (!popup_)
        return;
    std::unique_ptr<Popup> popup = std::move(popup_);
    popup->closing(cancelled);
    removeChild(popup.get());
    closed_.push_back(std::move(popup));
    setVisible(false);
}

void Overlay::refresh()
{
    closed_.clear();
    if (popup_)
        popup_->refresh();
}

void Overlay::paint(Canvas& canvas)
{
    if (!popup_ || !popup_->framed())
        return;
    const Point origin = popup_->origin();
    canvas.setColor(0x59000000);
    canvas.rectangleShadow(origin.x, origin.y + 6, popup_->w(), popup_->h(), 18);
}

bool Overlay::keyPress(const visage::KeyEvent& event)
{
    if (event.keyCode() != visage::KeyCode::Escape)
        return false;
    close(true);
    return true;
}

// --- Menu

namespace {
    constexpr float kItemHeight = 26.0f;
    constexpr float kMenuPadding = 4.0f;
    constexpr float kMaxMenuHeight = 216.0f;
}

Menu::Menu(Context& context, std::vector<Item> items)
    : Popup(context)
    , items_(std::move(items))
{
}

float Menu::heightFor(size_t numItems)
{
    return std::min(kMaxMenuHeight, static_cast<float>(numItems) * kItemHeight + 2.0f * kMenuPadding);
}

void Menu::layout()
{
    scroller_.setSizes(static_cast<float>(items_.size()) * kItemHeight + 2.0f * kMenuPadding, h());
}

void Menu::opened()
{
    Popup::opened();
    for (size_t i = 0; i < items_.size(); ++i) {
        const float top = static_cast<float>(i) * kItemHeight;
        if (items_[i].selected)
            scroller_.show(top - kItemHeight, top + 2.0f * kItemHeight + 2.0f * kMenuPadding);
    }
}

void Menu::paint(Canvas& canvas)
{
    paintPopupBox(canvas);
    const bool checks = std::any_of(items_.begin(), items_.end(), [](const Item& item) { return item.selected; });
    canvas.saveState();
    canvas.trimClampBounds(1, 1, w() - 2, h() - 2);
    for (size_t i = 0; i < items_.size(); ++i) {
        const Item& item = items_[i];
        const float y = kMenuPadding + static_cast<float>(i) * kItemHeight - scroller_.position();
        if (y + kItemHeight < 0.0f || y > h())
            continue;
        const bool current = static_cast<int>(i) == current_;
        if (current || item.selected) {
            canvas.setColor(current ? theme().itemHovered : theme().itemSelected);
            canvas.fill(1, y, w() - 2, kItemHeight);
        }
        if (item.selected) {
            canvas.setColor(theme().accent);
            drawIcon(canvas, kIconCheck, 16, y + kItemHeight * 0.5f, 1.5f);
        }
        const float left = checks ? 30.0f : 12.0f;
        canvas.setColor(theme().text);
        drawElidedText(canvas, item.text, Weight::Regular, 12, Align::kLeft, left, y, w() - left - 10, kItemHeight);
    }
    scroller_.paint(canvas, theme(), w());
    canvas.restoreState();
}

int Menu::itemAt(Point point) const
{
    const float y = point.y - kMenuPadding + scroller_.position();
    const int index = static_cast<int>(std::floor(y / kItemHeight));
    return point.x >= 0.0f && point.x < w() && index >= 0 && index < static_cast<int>(items_.size()) ? index : -1;
}

void Menu::hoverChanged()
{
    if (!hovered())
        current_ = -1;
}

void Menu::hoverMoved(Point point)
{
    current_ = itemAt(point);
    redraw();
}

void Menu::mouseDown(const MouseEvent& event)
{
    if (!event.isLeftButton())
        return;
    if (scroller_.press(at(event), w()))
        redraw();
    else
        choose(itemAt(at(event)));
}

void Menu::mouseDrag(const MouseEvent& event)
{
    if (scroller_.drag(at(event)))
        redraw();
}

void Menu::mouseUp(const MouseEvent&)
{
    scroller_.release();
}

bool Menu::mouseWheel(const MouseEvent& event)
{
    if (scroller_.wheel(event))
        hoverMoved(at(event));
    return true;
}

bool Menu::keyPress(const visage::KeyEvent& event)
{
    if (items_.empty())
        return false;
    const int count = static_cast<int>(items_.size());
    int current = current_;
    for (int i = 0; current < 0 && i < count; ++i) {
        if (items_[static_cast<size_t>(i)].selected)
            current = i;
    }
    switch (event.keyCode()) {
    case visage::KeyCode::Down:
        current_ = std::min(current + 1, count - 1);
        break;
    case visage::KeyCode::Up:
        current_ = std::max(current - 1, 0);
        break;
    case visage::KeyCode::Return:
    case visage::KeyCode::KPEnter:
        choose(current_);
        return true;
    default:
        return false;
    }
    scroller_.show(static_cast<float>(current_) * kItemHeight, static_cast<float>(current_ + 1) * kItemHeight + 2.0f * kMenuPadding);
    redraw();
    return true;
}

void Menu::choose(int index)
{
    if (index < 0)
        return;
    // Closing first, since the action may open another popup
    const std::function<void()> action = items_[static_cast<size_t>(index)].action;
    context_.overlay->close();
    if (action)
        action();
}

// --- TextField

TextField::TextField(Context& context)
    : context_(context)
{
    setJustification(Align::kLeft);
    setMultiLine(false);
    setSelectOnFocus(true);
}

void TextField::place(float x, float y, float width, float height, float margin)
{
    const float zoom = context_.zoom;
    setMargin(margin * zoom, 0);
    setBounds(x * zoom, y * zoom, width * zoom, height * zoom);
}

void TextField::begin(const std::string& text)
{
    setFont(sfizz2::font(Weight::Regular, 13 * context_.zoom, dpiScale()));
    setText(text);
    requestKeyboardFocus();
    selectAll();
}

// Visage only knows the main Enter key, not the one of the numeric keypad
static visage::KeyEvent withMainEnter(visage::KeyEvent event)
{
    if (event.key_code == visage::KeyCode::KPEnter)
        event.key_code = visage::KeyCode::Return;
    return event;
}

bool TextField::keyPress(const visage::KeyEvent& event)
{
    return TextEditor::keyPress(withMainEnter(event));
}

bool TextField::keyRelease(const visage::KeyEvent& event)
{
    return TextEditor::keyRelease(withMainEnter(event));
}

// --- Slider

using Kind = SliderSpec::Kind;

/// Field to type a value. It closes when it loses the focus.
class Slider::ValueField final : public TextField {
public:
    ValueField(Context& context, Slider& slider)
        : TextField(context)
        , slider_(slider)
    {
        onEnterKey() += [this] { slider_.stopEditing(false); };
        onEscapeKey() += [this] { slider_.stopEditing(true); };
        onFocusChange() += [this](bool focused, bool) {
            if (!focused)
                slider_.stopEditing(false);
        };
    }

    bool keyPress(const visage::KeyEvent& event) override
    {
        if (event.keyCode() != visage::KeyCode::Tab)
            return TextField::keyPress(event);
        slider_.stopEditing(false);
        if (slider_.onEditOther)
            slider_.onEditOther(event.isShiftDown() ? -1 : 1);
        return true;
    }

private:
    Slider& slider_;
};

namespace {
    constexpr float kLabelSize = 13.0f;
    constexpr float kLabelMargin = 12.0f; // before the track
    constexpr float kSliderRounding = 2.0f;
}

Slider::Slider(Context& context, SliderSpec spec)
    : Widget(context)
    , spec_(std::move(spec))
    , value_(context.host.value(spec_.param))
{
}

Slider::~Slider()
{
    editing_ = false; // removing the field takes its focus away
    if (dragging_)
        context_.host.endEdit(spec_.param);
}

std::string Slider::tooltip()
{
    if (editing_)
        return {};
    if (resetHovered_)
        return "Reset to " + valueText(spec_.fallback, true);
    if (valueHovered_)
        return !isController() ? "Click to type a value" : context_.state.highResolution ? "Click to type a value from 0 to 1"
                                                                                         : "Click to type a value from 0 to 127";
    if (labelHovered_ && !spec_.labelTooltip.empty())
        return spec_.labelTooltip;
    return labelHovered_ && labelElided() ? spec_.label : spec_.tooltip;
}

visage::Bounds Slider::tooltipArea() const
{
    if (resetHovered_)
        return { w() - kResetWidth, 0, kResetWidth, h() };
    if (valueHovered_)
        return { valueLeft(), 0, w() - valueLeft(), h() };
    return Widget::tooltipArea();
}

bool Slider::resettable() const
{
    return isController() && !editing_ && std::abs(value_ - spec_.fallback) > 1e-4f;
}

bool Slider::labelElided() const
{
    return textWidth(spec_.label, font(Weight::Regular, kLabelSize, 2.0f)) > spec_.labelWidth - kLabelMargin;
}

void Slider::setFallback(float value)
{
    if (value != spec_.fallback)
        redraw();
    spec_.fallback = value;
}

void Slider::hoverMoved(Point point)
{
    const bool onReset = overReset(point);
    const bool overValue = point.x >= valueLeft() && !onReset;
    if (overValue != valueHovered_ || onReset != resetHovered_)
        redraw();
    valueHovered_ = overValue;
    resetHovered_ = onReset;
    labelHovered_ = point.x < spec_.labelWidth - kLabelMargin;
}

void Slider::hoverChanged()
{
    valueHovered_ = valueHovered_ && hovered();
    resetHovered_ = resetHovered_ && hovered();
}

float Slider::position() const
{
    return std::clamp((value_ - spec_.min) / (spec_.max - spec_.min), 0.0f, 1.0f);
}

void Slider::refresh()
{
    if (dragging_ || visage::time::milliseconds() < keepUntil_)
        return;
    const float value = context_.host.value(spec_.param);
    if (value != value_) {
        value_ = value;
        redraw();
    }
}

std::string Slider::valueText(float value, bool withUnit) const
{
    switch (spec_.kind) {
    case Kind::Volume: {
        // The library applies the square of this controller
        const std::string text = value > 0.0f ? decimal(40.0 * std::log10(value), 1) : "-inf";
        return withUnit ? text + " dB" : text;
    }
    case Kind::Pan: {
        // The center is 64 in MIDI, which is not quite the middle
        const bool center = std::abs(value - 64.0f / 127.0f) < 1e-4f;
        const long pan = center ? 0 : std::lround((value - 0.5f) * 200.0f);
        if (!withUnit)
            return std::to_string(pan);
        return pan == 0 ? "Center" : std::to_string(std::abs(pan)) + (pan < 0 ? "% L" : "% R");
    }
    case Kind::Percent:
        return std::to_string(std::lround(value * 100.0f)) + (withUnit ? "%" : "");
    case Kind::Decibels:
        return decimal(value, 1) + (withUnit ? " dB" : "");
    case Kind::VelocityCurve:
        return withUnit ? velocityCurveText(value) : std::to_string(std::lround(value * 100.0f));
    default:
        return context_.state.highResolution ? decimal(value, 3) : std::to_string(std::lround(value * 127.0f));
    }
}

void Slider::commit(const std::string& text)
{
    if (spec_.kind == Kind::VelocityCurve) {
        if (const std::optional<float> curve = parseVelocityCurve(text))
            commitValue(*curve);
        return;
    }
    const std::optional<float> parsed = parseNumber(text);
    if (!parsed)
        return;
    const float number = *parsed;
    switch (spec_.kind) {
    case Kind::Volume:
        commitValue(std::pow(10.0f, number / 40.0f));
        break;
    case Kind::Pan:
        // Either negative or followed by L, as it is shown
        commitValue(0.5f + (text.find_first_of("lL") != std::string::npos ? -std::abs(number) : number) / 200.0f);
        break;
    case Kind::Percent:
        commitValue(number / 100.0f);
        break;
    case Kind::Decibels:
        commitValue(number);
        break;
    default:
        commitValue(editedInHighResolution_ ? number : number / 127.0f);
        break;
    }
}

void Slider::paint(Canvas& canvas)
{
    const float left = spec_.labelWidth;
    const float width = trackWidth();
    const float top = std::round(h() * 0.5f) - 2.0f;
    const float position = left + width * this->position();

    if (left > 0.0f) {
        canvas.setColor(theme().label);
        // Some characters start a little before their place, and would be cut at the edge
        const float width = left - kLabelMargin;
        if (spec_.detail.empty()) {
            drawElidedText(canvas, spec_.label, Weight::Regular, kLabelSize, Align::kRight, 0, 0, width, h());
        } else {
            const float middle = std::round(h() * 0.5f);
            drawElidedText(canvas, spec_.label, Weight::Regular, kLabelSize, Align::kRight, 0, middle - 14, width, 16);
            canvas.setColor(theme().secondaryText);
            drawText(canvas, spec_.detail, Weight::Regular, 10, Align::kRight, 0, middle + 1, width, 12);
        }
    }

    canvas.setColor(theme().sliderTrack);
    canvas.roundedRectangle(left, top, width, 4, kSliderRounding);

    const float start = spec_.kind == Kind::Pan || spec_.kind == Kind::VelocityCurve ? left + width * 0.5f : left;
    if (std::abs(position - start) > 0.5f) {
        const bool reversed = position < start;
        const visage::Color dark(theme().sliderFillStart);
        const visage::Color bright(theme().sliderFillEnd);
        canvas.setColor(visage::Brush::horizontal(reversed ? bright : dark, reversed ? dark : bright));
        canvas.roundedRectangle(std::min(start, position), top, std::abs(position - start), 4, kSliderRounding);
    }

    const bool active = hovered() || dragging_;
    canvas.setColor(active ? theme().sliderDefault : 0x8c000000 | (theme().sliderDefault & 0xffffff));
    canvas.fill(left + width * (spec_.fallback - spec_.min) / (spec_.max - spec_.min) - 1, top + 8, 2, 3);

    // The gap around the handle is transparent for the image behind, except
    // on the track itself
    const float handle = active ? 18.0f : 14.0f;
    canvas.setColor(theme().background);
    canvas.fill(position - 4, top, 8, 4);
    canvas.setColor(active ? theme().sliderHandleHovered : theme().sliderHandle);
    canvas.roundedRectangle(position - 2, top + 2 - handle * 0.5f, 4, handle, kSliderRounding);

    if (editing_)
        return;
    if (hovered()) { // it can be edited
        canvas.setColor(theme().field);
        canvas.fill(valueLeft(), std::round((h() - 22) * 0.5f), w() - valueLeft(), 22);
        if (resettable()) {
            canvas.setColor(resetHovered_ ? theme().text : theme().icon);
            drawIcon(canvas, kIconReset, w() - kResetWidth * 0.5f, std::round(h() * 0.5f), 1.2f);
        }
    }
    canvas.setColor(valueHovered_ || dragging_ ? theme().valueHovered : theme().text);
    drawText(canvas, valueText(value_, true), Weight::Medium, 13, Align::kLeft, left + width + 12, 0, spec_.valueWidth, h());
}

void Slider::mouseDown(const MouseEvent& event)
{
    const Point point = at(event);
    stopEditing(false);
    if (event.shouldTriggerPopup()) {
        openMenu();
        return;
    }
    if (!event.isLeftButton() || dragging_)
        return;
    const bool withModifier = event.isMainModifier() || event.isAltDown(); // as in many hosts
    if (withModifier || (event.repeatClickCount() == 2 && point.x < valueLeft())) {
        commitValue(spec_.fallback);
        return;
    }
    if (overReset(point)) {
        commitValue(spec_.fallback);
        hoverMoved(point);
        return;
    }
    if (point.x >= valueLeft()) {
        editValue();
        return;
    }
    if (point.x < spec_.labelWidth - 8)
        return;
    dragging_ = true;
    context_.host.beginEdit(spec_.param);
    // The handle comes under the mouse, unless the user wants to be precise
    dragPosition_ = (point.x - spec_.labelWidth) / trackWidth();
    dragOffset_ = event.isShiftDown() ? position() - dragPosition_ : 0.0f;
    drag(event);
}

void Slider::mouseDrag(const MouseEvent& event)
{
    if (dragging_)
        drag(event);
}

void Slider::mouseUp(const MouseEvent&)
{
    if (!dragging_)
        return;
    dragging_ = false;
    context_.host.endEdit(spec_.param);
    redraw();
}

bool Slider::mouseWheel(const MouseEvent& event)
{
    if (!wheelEnabled || dragging_ || editing_)
        return false;
    // macOS turns the wheel sideways with Shift
    const bool fine = event.isShiftDown();
    const float delta = fine && event.precise_wheel_delta_y == 0.0f ? event.precise_wheel_delta_x : event.precise_wheel_delta_y;
    float step = isController() && context_.state.highResolution ? 0.01f : 1.0f / 127.0f;
    float fineStep = 0.1f * step;
    if (spec_.kind == Kind::Decibels) {
        step = 0.5f;
        fineStep = 0.1f;
    } else if (spec_.kind == Kind::Percent) {
        step = 0.01f;
        fineStep = 0.001f;
    } else if (spec_.kind == Kind::VelocityCurve) { // shown without decimals
        step = 0.05f;
        fineStep = 0.01f;
    }
    commitValue(value_ + delta * (fine ? fineStep : step));
    return true;
}

void Slider::drag(const MouseEvent& event)
{
    const float previous = dragPosition_;
    dragPosition_ = (at(event).x - spec_.labelWidth) / trackWidth();
    if (event.isShiftDown())
        dragOffset_ -= 0.9f * (dragPosition_ - previous); // ten times slower than the mouse
    moveTo(dragPosition_ + dragOffset_);
}

void Slider::change(float value)
{
    value_ = std::clamp(value, spec_.min, spec_.max);
    keepUntil_ = visage::time::milliseconds() + 500;
    context_.host.setValue(spec_.param, value_);
    redraw();
}

void Slider::commitValue(float value)
{
    context_.host.beginEdit(spec_.param);
    change(value);
    context_.host.endEdit(spec_.param);
}

void Slider::layout()
{
    // The text of the field is at the same place as the value
    constexpr float margin = 6.0f;
    const float left = valueLeft();
    if (field_)
        field_->place(left, std::round((h() - 22) * 0.5f), w() - left, 22, margin);
}

void Slider::openMenu()
{
    // Another instrument can remove this slider while the menu is open
    const auto unlessGone = [alive = aliveToken()](std::function<void()> action) {
        return [alive, action = std::move(action)] {
            if (!alive.expired())
                action();
        };
    };
    std::vector<Menu::Item> items;
    items.push_back({ "Type a value", false, unlessGone([this] { editValue(); }) });
    items.push_back({ "Reset to " + valueText(spec_.fallback, true), false, unlessGone([this] { commitValue(spec_.fallback); }) });
    if (isController()) {
        const std::string name = "CC " + std::to_string(controllerOf(spec_.param));
        items.push_back({ "Copy \u201c" + name + "\u201d", false, unlessGone([this, name] { setClipboardText(name); }) });
    }
    constexpr float width = 164.0f;
    const float height = Menu::heightFor(items.size());
    const Point position = origin();
    context_.overlay->open(std::make_unique<Menu>(context_, std::move(items)), position.x + valueLeft(),
        position.y + std::round((h() + 22) * 0.5f) + 3, width, height);
}

void Slider::editValue()
{
    if (editing_)
        return;
    if (!field_) {
        field_ = std::make_unique<ValueField>(context_, *this);
        addChild(field_.get());
        layout();
    }
    editing_ = true;
    editedInHighResolution_ = context_.state.highResolution;
    editedText_ = valueText(value_, false);
    field_->setVisible(true);
    field_->begin(editedText_);
    redraw();
}

void Slider::stopEditing(bool cancelled)
{
    if (!editing_)
        return;
    editing_ = false; // first, since hiding the field takes its focus away
    const std::string text = field_->text().toUtf8();
    field_->setVisible(false);
    if (!cancelled && text != editedText_)
        commit(text);
    redraw();
}

} // namespace sfizz2
