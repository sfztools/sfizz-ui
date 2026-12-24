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

    constexpr float kStripHeight = 32.0f;
    constexpr float kArrowWidth = 30.0f;
    constexpr float kAllWidth = 74.0f;

    enum class KeyRole {
        Unused,
        Playable,
        Keyswitch,
        Active, // key switch
        Pressed,
    };

} // namespace

// --- KeyswitchStrip

class KeyswitchStrip::Grid final : public Popup {
public:
    static constexpr int kColumns = 6;
    static constexpr float kPitch = kStripHeight + 1;

    Grid(Context& context, std::vector<int> keys)
        : Popup(context)
        , keys_(std::move(keys))
        , instrument_(context.instrument)
        , current_(context.host.keyswitch())
    {
    }
    ~Grid() override { release(); }

    static float heightFor(size_t count)
    {
        return std::min(230.0f, static_cast<float>((count + kColumns - 1) / kColumns) * kPitch);
    }

    /// Name on the left and note on the right, also for the strip
    static void paintKey(const Theme& theme, Canvas& canvas, const InstrumentDescription& instrument,
        int key, bool active, bool hovered, float x, float y, float width)
    {
        canvas.setColor(active ? theme.activeKeyswitch : hovered ? theme.itemHovered
                                                                 : theme.keyswitch);
        canvas.fill(x, y, width, kStripHeight);
        const std::string& name = instrument.keyswitchLabel[static_cast<size_t>(key)];
        const std::string note = noteName(key);
        canvas.setColor(active ? theme.activeKeyswitchNote : theme.keyswitchNote);
        if (name.empty()) {
            drawText(canvas, note, Weight::Medium, 13, Align::kCenter, x, y, width, kStripHeight);
            return;
        }
        drawText(canvas, note, Weight::Regular, 12, Align::kRight, x + 10, y, width - 20, kStripHeight);
        canvas.setColor(active ? theme.activeKeyswitchText : theme.text);
        drawElidedText(canvas, name, Weight::Medium, 13, Align::kLeft, x + 10, y,
            width - 26 - textWidth(note, font(Weight::Regular, 12)), kStripHeight);
    }
    /// The whole name of a key, if `paintKey` has not enough room for it
    static std::string tooltipOf(const InstrumentDescription& instrument, int key, float width)
    {
        const std::string& name = instrument.keyswitchLabel[static_cast<size_t>(key)];
        const float available = width - 26 - textWidth(noteName(key), font(Weight::Regular, 12));
        return textWidth(name, font(Weight::Medium, 13)) > available ? name : std::string();
    }

    void refresh() override
    {
        if (instrument_ != context_.instrument) { // the keys may be others
            context_.overlay->close(true);
            return;
        }
        if (current_ != context_.host.keyswitch()) {
            current_ = context_.host.keyswitch();
            redraw();
        }
    }

    void closing(bool) override { release(); }

    std::string tooltip() override
    {
        return hoveredIndex_ >= 0 ? tooltipOf(*instrument_, keys_[static_cast<size_t>(hoveredIndex_)], keyWidth()) : std::string();
    }
    visage::Bounds tooltipArea() const override
    {
        const Point corner = cornerOf(std::max(0, hoveredIndex_));
        return { corner.x, corner.y, keyWidth(), kStripHeight };
    }

private:
    void layout() override
    {
        const auto rows = static_cast<float>((keys_.size() + kColumns - 1) / kColumns);
        scroller_.setSizes(rows * kPitch, h());
    }

    void paint(Canvas& canvas) override
    {
        canvas.setColor(theme().keyboard);
        canvas.fill(0, 0, w(), h());
        for (int i = 0; i < static_cast<int>(keys_.size()); ++i) {
            const Point corner = cornerOf(i);
            const int key = keys_[static_cast<size_t>(i)];
            if (corner.y + kPitch >= 0 && corner.y <= h())
                paintKey(theme(), canvas, *instrument_, key, key == current_, i == hoveredIndex_, corner.x, corner.y, keyWidth());
        }
        scroller_.paint(canvas, theme(), w());
    }

    float keyWidth() const { return (w() - (kColumns - 1)) / kColumns; }
    Point cornerOf(int index) const
    {
        return { static_cast<float>(index % kColumns) * (keyWidth() + 1), static_cast<float>(index / kColumns) * kPitch - scroller_.position() };
    }

    int indexAt(Point point) const
    {
        const int column = static_cast<int>(point.x / (w() / kColumns));
        const int row = static_cast<int>((point.y + scroller_.position()) / kPitch);
        const int index = row * kColumns + column;
        return point.x >= 0 && point.y >= 0 && column < kColumns && index < static_cast<int>(keys_.size()) ? index : -1;
    }

    void hoverMoved(Point point) override
    {
        if (indexAt(point) != hoveredIndex_) {
            hoveredIndex_ = indexAt(point);
            redraw();
        }
    }
    void hoverChanged() override
    {
        if (!hovered())
            hoveredIndex_ = -1;
    }

    void mouseDown(const MouseEvent& event) override
    {
        if (scroller_.press(at(event), w())) {
            redraw();
            return;
        }
        const int index = indexAt(at(event));
        if (!event.isLeftButton() || index < 0)
            return;
        release();
        pressed_ = keys_[static_cast<size_t>(index)];
        context_.host.note(pressed_, 1.0f);
    }
    void mouseDrag(const MouseEvent& event) override
    {
        if (scroller_.drag(at(event)))
            redraw();
    }
    void mouseUp(const MouseEvent&) override
    {
        scroller_.release();
        release();
    }
    bool mouseWheel(const MouseEvent& event) override
    {
        if (scroller_.wheel(event)) {
            hoverMoved(at(event));
            redraw();
        }
        return true;
    }

    void release()
    {
        if (pressed_ >= 0)
            context_.host.note(pressed_, 0.0f);
        pressed_ = -1;
    }

    const std::vector<int> keys_;
    const std::shared_ptr<const InstrumentDescription> instrument_;
    int current_;
    int hoveredIndex_ = -1;
    int pressed_ = -1;
    Scroller scroller_;
};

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

std::string KeyswitchStrip::tooltip()
{
    if (hoveredButton_ == kAll)
        return "All the key switches";
    return hoveredButton_ >= 0 ? Grid::tooltipOf(*instrument_, keyOf(hoveredButton_), bounds(hoveredButton_).second) : std::string();
}

visage::Bounds KeyswitchStrip::tooltipArea() const
{
    const auto [left, width] = hoveredButton_ != kNone ? bounds(hoveredButton_) : std::pair<float, float>(0.0f, w());
    return { left, 0, width, h() };
}

void KeyswitchStrip::refresh()
{
    if (instrument_ != context_.instrument) {
        release();
        hoveredButton_ = kNone;
        instrument_ = context_.instrument;
        keys_.clear();
        for (int key = 0; key < 128; ++key) {
            if (instrument_->keyswitchUsed.test(static_cast<size_t>(key)))
                keys_.push_back(key);
        }
        page_ = 0;
        current_ = -1;
        redraw();
    }
    const int current = context_.host.keyswitch();
    if (current != current_) {
        current_ = current;
        const auto it = std::find(keys_.begin(), keys_.end(), current);
        if (it != keys_.end())
            page_ = static_cast<int>(it - keys_.begin()) / kPageSize;
        redraw();
    }
}

int KeyswitchStrip::pages() const
{
    return (static_cast<int>(keys_.size()) + kPageSize - 1) / kPageSize;
}

std::pair<float, float> KeyswitchStrip::bounds(int button) const
{
    switch (button) {
    case kPrevious:
        return { 0.0f, kArrowWidth };
    case kNext:
        return { w() - kAllWidth - 1 - kArrowWidth, kArrowWidth };
    case kAll:
        return { w() - kAllWidth, kAllWidth };
    default:
        break;
    }
    const float left = paged() ? kArrowWidth + 1 : 0.0f;
    const float right = paged() ? w() - kAllWidth - kArrowWidth - 2 : w();
    const float count = paged() ? kPageSize : static_cast<float>(keys_.size());
    const float width = (right - left - (count - 1)) / count;
    return { left + static_cast<float>(button) * (width + 1), width };
}

int KeyswitchStrip::buttonAt(Point point) const
{
    if (paged()) {
        for (int button : { kPrevious, kNext, kAll }) {
            const auto [left, width] = bounds(button);
            if (point.x >= left && point.x < left + width)
                return button;
        }
    }
    const int count = paged() ? kPageSize : static_cast<int>(keys_.size());
    for (int i = 0; i < count; ++i) {
        const auto [left, width] = bounds(i);
        const int index = i + (paged() ? page_ * kPageSize : 0);
        if (point.x >= left && point.x < left + width && index < static_cast<int>(keys_.size()))
            return i;
    }
    return kNone;
}

void KeyswitchStrip::paint(Canvas& canvas)
{
    canvas.setColor(theme().keyboard);
    canvas.fill(0, 0, w(), h());

    if (paged()) {
        for (int button : { kPrevious, kNext, kAll }) {
            const auto [left, width] = bounds(button);
            canvas.setColor(button == hoveredButton_ ? theme().itemHovered : theme().stripButton);
            canvas.fill(left, 0, width, kStripHeight);
            canvas.setColor(theme().label);
            if (button == kAll) {
                drawText(canvas, "All " + std::to_string(keys_.size()), Weight::Regular, 13, Align::kLeft, left + 10, 0, width - 20, kStripHeight);
                drawIcon(canvas, kIconUp, left + width - 16, kStripHeight * 0.5f);
            } else {
                drawIcon(canvas, button == kPrevious ? kIconPrevious : kIconNext, left + width * 0.5f, kStripHeight * 0.5f);
            }
        }
    }
    const int first = paged() ? page_ * kPageSize : 0;
    const int count = std::min(paged() ? kPageSize : static_cast<int>(keys_.size()), static_cast<int>(keys_.size()) - first);
    for (int i = 0; i < count; ++i) {
        const int key = keys_[static_cast<size_t>(first + i)];
        const auto [left, width] = bounds(i);
        Grid::paintKey(theme(), canvas, *instrument_, key, key == current_, i == hoveredButton_, left, 0, width);
    }
}

void KeyswitchStrip::mouseDown(const MouseEvent& event)
{
    if (!event.isLeftButton())
        return;
    const int button = buttonAt(at(event));
    if (button == kPrevious || button == kNext) {
        page_ = (page_ + (button == kNext ? 1 : pages() - 1)) % pages();
        hoverMoved(at(event));
        redraw();
    } else if (button == kAll) {
        const float height = Grid::heightFor(keys_.size());
        context_.overlay->open(std::make_unique<Grid>(context_, keys_), 0, origin().y - height, w(), height);
    } else if (button != kNone) {
        release();
        pressedKey_ = keyOf(button);
        context_.host.note(pressedKey_, 1.0f);
    }
}

void KeyswitchStrip::mouseUp(const MouseEvent&)
{
    release();
}

void KeyswitchStrip::hoverChanged()
{
    if (!hovered())
        hoveredButton_ = kNone;
}

void KeyswitchStrip::hoverMoved(Point point)
{
    if (buttonAt(point) != hoveredButton_) {
        hoveredButton_ = buttonAt(point);
        redraw();
    }
}

// --- Keyboard

namespace {

    constexpr float kKeysTop = 4.0f;
    // Lines above the keys, for the ranges of the samples
    constexpr size_t kMaxRows = 3;
    constexpr float kRowPitch = 3.0f;
    constexpr float kRowHeight = 2.0f;
    constexpr float kKeysTopWithRanges = 12.0f;
    constexpr int kWhitesBefore[12] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };

    bool isBlack(int key)
    {
        const int note = key % 12;
        return note == 1 || note == 3 || note == 6 || note == 8 || note == 10;
    }
    int whitesBelow(int key) { return key / 12 * 7 + kWhitesBefore[key % 12]; }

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
    const bool loaded = instrument_ != context_.instrument;
    if (loaded) {
        instrument_ = context_.instrument;
        const auto used = [this](int from, int to) {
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
    if (loaded || switched)
        updateRanges();

    std::bitset<128> down;
    for (int key = 0; key < 128; ++key)
        down.set(static_cast<size_t>(key), context_.host.keyDown(key));
    if (loaded || switched || down != down_)
        redraw();
    down_ = down;
}

void Keyboard::updateRanges()
{
    const auto& played = instrument_->playedKeys;
    for (int key = 0; key < 128; ++key) {
        const auto index = static_cast<size_t>(key);
        playable_.set(index, played.empty() ? instrument_->keyUsed.test(index) : std::any_of(played.begin(), played.end(), [this, key](const KeySpan& span) {
            return key >= span.low && key <= span.high && span.selectedBy(current_);
        }));
    }

    ranges_.clear();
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
    const std::string& name = instrument_->keyswitchUsed.test(index) ? instrument_->keyswitchLabel[index] : instrument_->keyLabel[index];
    std::string text = name.empty() ? noteName(key) : name + " (" + noteName(key) + ")";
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
    return { key < 0 ? 0.0f : keyLeft(key), 0, whiteWidth(), h() };
}

float Keyboard::whiteWidth() const
{
    return w() / static_cast<float>(whitesBelow(endKey_) - whitesBelow(firstKey_));
}

float Keyboard::keyLeft(int key) const
{
    return static_cast<float>(whitesBelow(key) - whitesBelow(firstKey_)) * whiteWidth() - (isBlack(key) ? 0.3f * whiteWidth() : 0.0f);
}

/// Where a key starts at the top of the keyboard, between the black ones. It can
/// be the one after the last.
float Keyboard::slotLeft(int key) const
{
    if (key >= endKey_)
        return w();
    return !isBlack(key) && key > 0 && isBlack(key - 1) ? keyLeft(key - 1) + 0.6f * whiteWidth() : keyLeft(key);
}

int Keyboard::keyAt(Point point) const
{
    for (const bool black : { true, false }) {
        if (black && point.y > keysTop() + (h() - keysTop()) * 44.0f / 72.0f)
            continue;
        for (int key = firstKey_; key < endKey_; ++key) {
            const float left = keyLeft(key);
            if (isBlack(key) == black && point.x >= left && point.x < left + whiteWidth() * (black ? 0.6f : 1.0f))
                return key;
        }
    }
    return -1;
}

void Keyboard::paint(Canvas& canvas)
{
    canvas.setColor(theme().keyboard);
    canvas.fill(0, 0, w(), h());
    if (!instrument_)
        return;

    const auto roleOf = [this](int key) {
        const auto index = static_cast<size_t>(key);
        if (key == pressed_ || down_.test(index))
            return KeyRole::Pressed;
        if (instrument_->keyswitchUsed.test(index))
            return key == current_ ? KeyRole::Active : KeyRole::Keyswitch;
        return playable_.test(index) ? KeyRole::Playable : KeyRole::Unused;
    };
    const float white = whiteWidth();
    const float top = keysTop();
    const float height = h() - top;
    paintRanges(canvas);
    for (int key = firstKey_; key < endKey_; ++key) {
        if (isBlack(key))
            continue;
        const KeyRole role = roleOf(key);
        const Theme& t = theme();
        const uint32_t colors[] = { t.whiteKeyUnused, t.whiteKey, t.whiteKeyswitch, t.activeKeyswitch, t.pressedKey };
        canvas.setColor(colors[static_cast<int>(role)]);
        canvas.fill(keyLeft(key) + 0.5f, top, white - 1, height);
        if (key % 12 == 0 && key >= 12) {
            const uint32_t texts[] = { t.octaveTextUnused, t.octaveText, t.octaveTextKeyswitch, t.octaveTextActive, t.octaveText };
            canvas.setColor(texts[static_cast<int>(role)]);
            // In the part which the black key leaves visible
            drawText(canvas, std::to_string(key / 12 - 1), Weight::Regular, 9, Align::kCenter, keyLeft(key) - 1, top + 6, white * 0.7f + 2, 12);
        }
    }
    for (int key = firstKey_; key < endKey_; ++key) {
        if (!isBlack(key))
            continue;
        const Theme& t = theme();
        const uint32_t colors[] = { t.blackKeyUnused, t.blackKey, t.blackKeyswitch, t.activeKeyswitch, t.pressedKey };
        canvas.setColor(colors[static_cast<int>(roleOf(key))]);
        canvas.fill(keyLeft(key), top, white * 0.6f, height * 44.0f / 72.0f);
    }
}

void Keyboard::paintRanges(Canvas& canvas)
{
    const auto paintLine = [&](int low, int high, size_t row, uint32_t color) {
        const float left = slotLeft(low) + 0.5f;
        canvas.setColor(color);
        // The first row is the closest to the keys
        canvas.fill(left, kKeysTopWithRanges - static_cast<float>(row + 1) * kRowPitch - 1.0f, slotLeft(high + 1) - 0.5f - left, kRowHeight);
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
    const float height = (h() - keysTop()) * (isBlack(key) ? 44.0f / 72.0f : 1.0f);
    pressed_ = key;
    context_.host.note(key, std::clamp((point.y - keysTop()) / height, 0.05f, 1.0f)); // louder at the bottom
    redraw();
}

void Keyboard::release()
{
    if (pressed_ < 0)
        return;
    context_.host.note(pressed_, 0.0f);
    pressed_ = -1;
    redraw();
}

} // namespace sfizz2
