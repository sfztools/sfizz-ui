// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Panels.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace sfizz2 {

namespace {

    constexpr float kButtonHeight = 32.0f; // of the key switches
    constexpr float kMoreWidth = 74.0f;
    constexpr int kPageSize = 5; // key switches of the strip, when there are more
    constexpr int kMaxWithoutPages = 6;
    constexpr int kColumns = 6; // of the grid
    constexpr float kPitch = kButtonHeight + 1;
    constexpr float kMaxGridHeight = 230.0f;

    enum class KeyRole {
        Unused,
        Playable,
        Keyswitch,
        Hovered, // key switch, here or in the strip
        Active, // key switch
        Pressed,
        PressedUnused,
    };

    float gridHeight(size_t numKeys)
    {
        const size_t rows = (numKeys + kColumns - 1) / kColumns;
        return static_cast<float>(rows) * kPitch;
    }

} // namespace

// --- KeyswitchStrip

KeyswitchStrip::KeyswitchStrip(Context& context)
    : Widget(context)
{
}

KeyswitchStrip::~KeyswitchStrip()
{
    release();
}

void KeyswitchStrip::release()
{
    if (pressedKey_ >= 0)
        context_.host.note(pressedKey_, 0.0f);
    pressedKey_ = -1;
}

bool KeyswitchStrip::paged() const
{
    return keys_.size() > kMaxWithoutPages;
}

bool KeyswitchStrip::expanded() const
{
    // The settings need the room
    return expanded_ && paged() && context_.state.page == Page::Controls;
}

float KeyswitchStrip::preferredHeight() const
{
    if (keys_.empty())
        return 0.0f;
    return kButtonHeight + (expanded() ? std::min(kMaxGridHeight, gridHeight(keys_.size())) : 0.0f);
}

void KeyswitchStrip::layout()
{
    scroller_.setSizes(expanded() ? gridHeight(keys_.size()) : 0.0f, h() - kButtonHeight);
}

std::string KeyswitchStrip::tooltip()
{
    if (hoveredButton_ == kNone)
        return {};
    if (hoveredButton_ == kMore)
        return expanded() ? "Show fewer key switches" : "All the key switches";
    const int key = keys_[static_cast<size_t>(hoveredButton_)];
    const std::string& name = instrument_->keyswitchLabel[static_cast<size_t>(key)];
    return (name.empty() ? "Click" : name + ": click") + ", or press " + noteName(key);
}

visage::Bounds KeyswitchStrip::tooltipArea() const
{
    return hoveredButton_ != kNone ? bounds(hoveredButton_) : Widget::tooltipArea();
}

void KeyswitchStrip::refresh()
{
    if (instrument_ != context_.instrument) {
        release();
        instrument_ = context_.instrument;
        std::vector<int> keys;
        for (int key = 0; key < 128; ++key) {
            if (instrument_->keyswitchUsed.test(static_cast<size_t>(key)))
                keys.push_back(key);
        }
        if (keys != keys_) { // or the same file, loaded again
            keys_ = std::move(keys);
            expanded_ = false;
            first_ = 0;
        }
        setHoveredButton(kNone);
        current_ = -1;
        redraw();
    }
    const int current = context_.host.keyswitch();
    if (current != current_) {
        current_ = current;
        const auto it = std::find(keys_.begin(), keys_.end(), current);
        if (it != keys_.end() && paged())
            first_ = static_cast<int>(it - keys_.begin()) / kPageSize * kPageSize;
        redraw();
    }
    if (context_.keyboardKey != hoveredKey_) {
        hoveredKey_ = context_.keyboardKey;
        redraw();
    }
}

visage::Bounds KeyswitchStrip::bounds(int button) const
{
    if (button == kMore)
        return { w() - kMoreWidth, h() - kButtonHeight, kMoreWidth, kButtonHeight };
    if (expanded()) {
        const float width = (w() - (kColumns - 1)) / kColumns;
        const int row = button / kColumns, column = button % kColumns;
        return { static_cast<float>(column) * (width + 1), static_cast<float>(row) * kPitch - scroller_.position(), width, kButtonHeight };
    }
    const float count = paged() ? kPageSize : static_cast<float>(keys_.size());
    const float width = ((paged() ? w() - kMoreWidth - 1 : w()) - (count - 1)) / count;
    return { static_cast<float>(button - first_) * (width + 1), 0, width, kButtonHeight };
}

int KeyswitchStrip::buttonAt(Point point) const
{
    if (paged() && bounds(kMore).contains(point))
        return kMore;
    if (expanded() && point.y >= h() - kButtonHeight)
        return kNone;
    const int count = static_cast<int>(keys_.size());
    const int first = expanded() ? 0 : first_;
    const int last = expanded() || !paged() ? count : std::min(count, first_ + kPageSize);
    for (int i = first; i < last; ++i) {
        if (bounds(i).contains(point))
            return i;
    }
    return kNone;
}

/// Name on the left and note on the right
void KeyswitchStrip::paintButton(Canvas& canvas, int button) const
{
    const visage::Bounds area = bounds(button);
    const float x = area.x(), y = area.y(), width = area.width();
    const int key = keys_[static_cast<size_t>(button)];
    const bool active = key == current_;
    const bool isHovered = button == hoveredButton_ || key == hoveredKey_;
    canvas.setColor(active ? theme().activeKeyswitch : isHovered ? theme().itemHovered
                                                                 : theme().keyswitch);
    canvas.fill(x, y, width, kButtonHeight);
    if (!active) { // the color of its key
        canvas.setColor(theme().keyswitchLine);
        canvas.fill(x, y + kButtonHeight - 3, width, 3);
    }
    const std::string& name = instrument_->keyswitchLabel[static_cast<size_t>(key)];
    const std::string note = noteName(key);
    canvas.setColor(active ? theme().activeKeyswitchNote : theme().keyswitchNote);
    if (name.empty()) {
        drawText(canvas, note, Weight::Medium, 13, Align::kCenter, x, y, width, kButtonHeight);
        return;
    }
    drawText(canvas, note, Weight::Regular, 12, Align::kRight, x + 10, y, width - 20, kButtonHeight);
    canvas.setColor(active ? theme().activeKeyswitchText : theme().text);
    drawElidedText(canvas, name, Weight::Medium, 13, Align::kLeft, x + 10, y,
        width - 26 - textWidth(note, font(Weight::Regular, 12, 2.0f)), kButtonHeight);
}

void KeyswitchStrip::paint(Canvas& canvas)
{
    canvas.setColor(theme().keyboard);
    canvas.fill(0, 0, w(), h());
    if (keys_.empty())
        return;

    const bool grid = expanded();
    const int count = static_cast<int>(keys_.size());
    if (grid) {
        canvas.saveState();
        canvas.trimClampBounds(0, 0, w(), h() - kButtonHeight);
        for (int i = 0; i < count; ++i) {
            const visage::Bounds area = bounds(i);
            if (area.bottom() >= 0 && area.y() <= h())
                paintButton(canvas, i);
        }
        scroller_.paint(canvas, theme(), w());
        canvas.restoreState();
        canvas.setColor(theme().stripButton);
        canvas.fill(0, h() - kButtonHeight, w() - kMoreWidth - 1, kButtonHeight);
        canvas.setColor(theme().label);
        drawText(canvas, "Key switches: click one, or press its key on your keyboard", Weight::Regular, 13, Align::kLeft,
            12, h() - kButtonHeight, w() - kMoreWidth - 24, kButtonHeight);
    } else {
        for (int i = first_; i < (paged() ? std::min(count, first_ + kPageSize) : count); ++i)
            paintButton(canvas, i);
    }
    if (paged()) {
        const visage::Bounds area = bounds(kMore);
        canvas.setColor(hoveredButton_ == kMore ? theme().itemHovered : theme().stripButton);
        canvas.fill(area.x(), area.y(), kMoreWidth, kButtonHeight);
        canvas.setColor(theme().label);
        drawText(canvas, grid ? "Less" : "All " + std::to_string(count), Weight::Regular, 13, Align::kLeft,
            area.x() + 10, area.y(), kMoreWidth - 20, kButtonHeight);
        drawIcon(canvas, grid ? kIconLess : kIconUp, area.right() - 16, area.y() + kButtonHeight * 0.5f);
    }
}

void KeyswitchStrip::mouseDown(const MouseEvent& event)
{
    if (!event.isLeftButton())
        return;
    const Point point = at(event);
    if (expanded() && point.y < h() - kButtonHeight && scroller_.press(point, w())) {
        redraw();
        return;
    }
    const int button = buttonAt(point);
    if (button == kMore) {
        expanded_ = !expanded_; // the window then changes the height
        setHoveredButton(kNone);
        redraw();
    } else if (button != kNone) {
        release();
        pressedKey_ = keys_[static_cast<size_t>(button)];
        context_.host.note(pressedKey_, 1.0f);
    }
}

void KeyswitchStrip::mouseDrag(const MouseEvent& event)
{
    if (scroller_.drag(at(event)))
        redraw();
}

void KeyswitchStrip::mouseUp(const MouseEvent&)
{
    scroller_.release();
    release();
}

bool KeyswitchStrip::mouseWheel(const MouseEvent& event)
{
    if (!paged())
        return false;
    if (expanded()) {
        if (!scroller_.wheel(event))
            return false;
    } else {
        // A trackpad sends many small steps
        wheel_ += event.precise_wheel_delta_y;
        const int pages = static_cast<int>(wheel_);
        wheel_ -= static_cast<float>(pages);
        const int last = (static_cast<int>(keys_.size()) - 1) / kPageSize * kPageSize;
        first_ = std::clamp(first_ - pages * kPageSize, 0, last);
    }
    hoverMoved(at(event));
    redraw();
    return true;
}

void KeyswitchStrip::setHoveredButton(int button)
{
    hoveredButton_ = button;
    context_.keyswitchButton = button >= 0 ? keys_[static_cast<size_t>(button)] : -1;
}

void KeyswitchStrip::hoverChanged()
{
    if (!hovered())
        setHoveredButton(kNone);
}

void KeyswitchStrip::hoverMoved(Point point)
{
    const int button = buttonAt(point);
    if (button != hoveredButton_) {
        setHoveredButton(button);
        redraw();
    }
}

// --- Keyboard

namespace {

    constexpr float kKeysTop = 4.0f;
    // Lines above the keys, for the ranges of the samples
    constexpr size_t kMaxRows = 3;
    constexpr float kRowHeight = 2.0f;
    constexpr float kRowGap = 1.0f;
    constexpr float kRowsBottom = 10.0f;
    constexpr float kKeysTopWithRanges = 12.0f;
    constexpr float kBlackKeyHeight = 44.0f / 72.0f; // of the white ones

    std::string counted(int count, const char* name)
    {
        return count > 1 ? ", " + std::to_string(count) + " " + name : std::string();
    }

} // namespace

Keyboard::Keyboard(Context& context)
    : Widget(context)
{
}

Keyboard::~Keyboard()
{
    release();
}

void Keyboard::refresh()
{
    const bool loaded = instrument_ != context_.instrument || status_ != context_.status;
    if (loaded) {
        status_ = context_.status;
        instrument_ = context_.instrument;
        const auto used = [this](int from, int to) {
            if (status_ == InstrumentStatus::None || status_ == InstrumentStatus::Unknown) // the test tone has them all
                return false;
            for (int key = from; key < to; ++key) {
                if (instrument_->keyUsed.test(static_cast<size_t>(key)) || instrument_->keyswitchUsed.test(static_cast<size_t>(key)))
                    return true;
            }
            return false;
        };
        firstKey_ = used(0, 12) ? 0 : 12;
        endKey_ = used(120, 128) ? 128 : 120;
    }
    const int current = context_.host.keyswitch();
    const bool switched = current != current_;
    current_ = current;
    const bool changed = loaded || switched || hoveredButton_ != context_.keyswitchButton;
    hoveredButton_ = context_.keyswitchButton;
    if (changed)
        updateRanges();

    std::bitset<128> down;
    for (int key = 0; key < 128; ++key)
        down.set(static_cast<size_t>(key), context_.host.keyDown(key));
    if (changed || down != down_)
        redraw();
    down_ = down;
}

void Keyboard::updateRanges()
{
    const auto& played = instrument_->playedKeys;
    for (int key = 0; key < 128; ++key) {
        const auto index = static_cast<size_t>(key);
        const auto plays = [this, key](const KeySpan& span) { return key >= span.low && key <= span.high && span.selectedBy(current_); };
        const bool playable = played.empty() ? instrument_->keyUsed.test(index) : std::any_of(played.begin(), played.end(), plays);
        // All of them play the test tone, or may play what is loading
        playable_.set(index, playable || status_ == InstrumentStatus::None || status_ == InstrumentStatus::Unknown);
    }

    ranges_.clear();
    if (status_ == InstrumentStatus::Unknown)
        return;
    for (const KeySpan& span : instrument_->keySpans) {
        if (span.selectedBy(current_))
            ranges_.push_back({ span, 0 });
    }
    // The same samples can be both in all the articulations and in this one
    const auto values = [](const Range& range) { return std::make_tuple(range.span.low, -range.span.high, range.span.root); };
    std::sort(ranges_.begin(), ranges_.end(), [&values](const Range& a, const Range& b) { return values(a) < values(b); });
    ranges_.erase(std::unique(ranges_.begin(), ranges_.end(), [&values](const Range& a, const Range& b) { return values(a) == values(b); }), ranges_.end());

    // Those which overlap go in other rows, as long as there are
    std::array<int, kMaxRows> ends;
    ends.fill(-1);
    for (Range& range : ranges_) {
        while (range.row + 1 < ends.size() && ends[range.row] >= range.span.low)
            ++range.row;
        ends[range.row] = std::max(ends[range.row], range.span.high);
    }
}

float Keyboard::keysTop() const
{
    // The same for all the key switches, so that the keys don't move
    return instrument_ && !instrument_->keySpans.empty() ? kKeysTopWithRanges : kKeysTop;
}

std::string Keyboard::tooltip()
{
    const int key = keyAt(pointer_);
    if (key < 0 || !instrument_)
        return {};
    const auto index = static_cast<size_t>(key);
    const auto named = [](const std::string& name, int k) { return name.empty() ? noteName(k) : name + " (" + noteName(k) + ")"; };
    const auto& keyswitchNames = instrument_->keyswitchLabel;
    if (instrument_->keyswitchUsed.test(index))
        return noteName(key) + ": key switch" + (keyswitchNames[index].empty() ? "" : ", " + keyswitchNames[index]);
    std::string text = named(instrument_->keyLabel[index], key);
    if (status_ == InstrumentStatus::None)
        return text + ": test tone";
    if (status_ == InstrumentStatus::Unknown)
        return text;
    if (!playable_.test(index)) {
        if (waiting())
            return text + ": choose a key switch first";
        const bool switched = current_ >= 0 && instrument_->keyswitchUsed.test(static_cast<size_t>(current_));
        const std::string& name = switched ? keyswitchNames[static_cast<size_t>(current_)] : std::string();
        return text + ": no sound" + (switched ? " with " + (name.empty() ? noteName(current_) : name) : "");
    }

    int numSamples = 0;
    const Range* first = nullptr;
    for (const Range& range : ranges_) {
        if (key < range.span.low || key > range.span.high)
            continue;
        ++numSamples;
        first = first ? first : &range;
    }
    if (numSamples > 1)
        text += ": " + std::to_string(numSamples) + " samples";
    else if (numSamples == 1 && first->span.low == first->span.high)
        text += ": its own sample";
    else if (numSamples == 1)
        text += ": sample" + (first->span.root >= 0 ? " recorded at " + noteName(first->span.root) + "," : std::string())
            + " covers " + noteName(first->span.low) + " to " + noteName(first->span.high);
    const auto& layers = instrument_->keyLayers;
    // Another key than those of the instrument can be the current one
    const bool known = std::any_of(layers.begin(), layers.end(), [this](const KeyLayers& l) { return l.keyswitch == current_; });
    const int keyswitch = known ? current_ : -1;
    const auto it = std::find_if(layers.begin(), layers.end(),
        [key, keyswitch](const KeyLayers& l) { return l.keyswitch == keyswitch && key >= l.low && key <= l.high; });
    if (it != layers.end())
        text += counted(it->velocityLayers, "velocity layers") + counted(it->roundRobins, "round robins");
    return text;
}

visage::Bounds Keyboard::tooltipArea() const
{
    const int key = keyAt(pointer_);
    if (key < 0)
        return { 0, 0, 0, h() };
    const KeyboardLayout keys = keyLayout();
    return { keys.left(key), 0, keys.width(key), h() };
}

KeyboardLayout Keyboard::keyLayout() const
{
    return { firstKey_, endKey_, w(), context_.zoom * dpiScale() };
}

int Keyboard::keyAt(Point point) const
{
    return keyLayout().keyAt(point.x, point.y <= keysTop() + (h() - keysTop()) * kBlackKeyHeight);
}

void Keyboard::paint(Canvas& canvas)
{
    canvas.setColor(theme().keyboard);
    canvas.fill(0, 0, w(), h());
    if (!instrument_)
        return;

    const auto roleOf = [this](int key) {
        const auto index = static_cast<size_t>(key);
        const bool pressed = key == pressed_ || down_.test(index);
        if (instrument_->keyswitchUsed.test(index)) {
            const bool isHovered = pressed || key == hoveredButton_ || key == context_.keyboardKey;
            return key == current_ ? KeyRole::Active : isHovered ? KeyRole::Hovered
                                                                 : KeyRole::Keyswitch;
        }
        if (pressed)
            return playable_.test(index) ? KeyRole::Pressed : KeyRole::PressedUnused;
        return playable_.test(index) ? KeyRole::Playable : KeyRole::Unused;
    };
    const KeyboardLayout keys = keyLayout();
    const float top = keysTop();
    const float height = h() - top;
    paintRanges(canvas);
    for (int key = firstKey_; key < endKey_; ++key) {
        if (KeyboardLayout::isBlack(key))
            continue;
        const KeyRole role = roleOf(key);
        const Theme& t = theme();
        const uint32_t colors[] = { t.whiteKeyUnused, t.whiteKey, t.whiteKeyswitch, t.hoveredKeyswitch, t.activeKeyswitch, t.pressedKey, t.pressedKeyUnused };
        canvas.setColor(colors[static_cast<int>(role)]);
        canvas.fill(keys.left(key), top, keys.width(key), height);
        if (key % 12 == 0 && key >= 12) {
            const uint32_t texts[] = { t.octaveTextUnused, t.octaveText, t.octaveTextKeyswitch, t.octaveTextKeyswitch, t.octaveTextActive, t.octaveTextPressed, t.octaveTextPressedUnused };
            canvas.setColor(texts[static_cast<int>(role)]);
            // In the part which the black key leaves visible
            drawText(canvas, std::to_string(key / 12 - 1), Weight::Regular, 9, Align::kCenter,
                keys.left(key) - 1, top + 6, keys.left(key + 1) - keys.left(key) + 2, 12);
        }
    }
    for (int key = firstKey_; key < endKey_; ++key) {
        if (!KeyboardLayout::isBlack(key))
            continue;
        const Theme& t = theme();
        const uint32_t colors[] = { t.blackKeyUnused, t.blackKey, t.blackKeyswitch, t.hoveredKeyswitch, t.activeKeyswitch, t.pressedKey, t.pressedKeyUnused };
        canvas.setColor(colors[static_cast<int>(roleOf(key))]);
        canvas.fill(keys.left(key), top, keys.width(key), height * kBlackKeyHeight);
    }
    if (waiting()) {
        const std::string text = "Choose a key switch above to hear this instrument";
        const float width = textWidth(text, font(Weight::Regular, 13, 2.0f)) + 28;
        const float left = std::round((w() - width) * 0.5f);
        canvas.setColor(theme().keyboard);
        canvas.fill(left, 34, width, 26);
        canvas.setColor(theme().text);
        drawText(canvas, text, Weight::Regular, 13, Align::kCenter, left, 34, width, 26);
    }
}

bool Keyboard::waiting() const
{
    return instrument_ && status_ == InstrumentStatus::Loaded && instrument_->keyswitchUsed.any() && playable_.none();
}

void Keyboard::paintRanges(Canvas& canvas)
{
    const KeyboardLayout keys = keyLayout();
    // On pixels as the keys, so that all the rows look the same
    const float height = keys.snap(kRowHeight);
    const float pitch = height + keys.snap(kRowGap);
    const auto paintLine = [&](int low, int high, size_t row, uint32_t color) {
        const float left = keys.slotLeft(low);
        canvas.setColor(color);
        // The first row is the closest to the keys
        const float top = keys.snap(kRowsBottom) - height - static_cast<float>(row) * pitch;
        canvas.fill(left, top, keys.slotLeft(high + 1) - keys.gap() - left, height);
    };
    const int highlighted = highlightedKey();
    for (const Range& range : ranges_) {
        const bool bright = highlighted >= range.span.low && highlighted <= range.span.high;
        paintLine(range.span.low, range.span.high, range.row, bright ? theme().keyRangeHovered : theme().keyRange);
    }
    for (const Range& range : ranges_) {
        // It is obvious for a single key
        if (range.span.root >= 0 && range.span.low < range.span.high)
            paintLine(range.span.root, range.span.root, range.row, theme().keyRoot);
    }
}

/// The one whose samples are highlighted, or -1
int Keyboard::highlightedKey() const
{
    if (pressed_ >= 0)
        return pressed_;
    return hovered() ? keyAt(pointer_) : -1;
}

void Keyboard::hoverMoved(Point point)
{
    const int previous = highlightedKey();
    pointer_ = point;
    if (highlightedKey() != previous)
        redraw();
    updateHoveredKey();
}

void Keyboard::hoverChanged()
{
    updateHoveredKey();
}

/// Tell the strip which key switch is under the mouse
void Keyboard::updateHoveredKey()
{
    const int key = highlightedKey();
    context_.keyboardKey = key >= 0 && instrument_ && instrument_->keyswitchUsed.test(static_cast<size_t>(key)) ? key : -1;
}

void Keyboard::mouseDown(const MouseEvent& event)
{
    // The lines above the keys are only to look at
    if (event.isLeftButton() && at(event).y >= keysTop())
        press(at(event));
}

void Keyboard::mouseDrag(const MouseEvent& event)
{
    pointer_ = at(event);
    if (pressed_ >= 0)
        press(pointer_);
}

void Keyboard::mouseUp(const MouseEvent&)
{
    release();
}

void Keyboard::press(Point point)
{
    point.y = std::clamp(point.y, 0.0f, h());
    const int key = keyAt(point);
    if (key == pressed_ || key < 0)
        return;
    release();
    const float height = (h() - keysTop()) * (KeyboardLayout::isBlack(key) ? kBlackKeyHeight : 1.0f);
    pressed_ = key;
    context_.host.note(key, std::clamp((point.y - keysTop()) / height, 0.05f, 1.0f)); // louder at the bottom
    updateHoveredKey();
    redraw();
}

void Keyboard::release()
{
    if (pressed_ < 0)
        return;
    context_.host.note(pressed_, 0.0f);
    pressed_ = -1;
    updateHoveredKey();
    redraw();
}

} // namespace sfizz2
