// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Problems.h"
#include "../platform/Desktop.h"
#include <algorithm>

namespace sfizz2 {

namespace {

    constexpr float kPadding = 12.0f;
    constexpr float kMargin = 16.0f; // on the left and the right
    constexpr float kLineHeight = 17.0f;
    constexpr float kGap = 6.0f; // between problems
    constexpr float kMaxHeight = 360.0f; // of the contents
    constexpr float kIndent = 12.0f; // of the items, after their mark
    constexpr float kMarkSize = 4.0f;
    constexpr float kFooter = 32.0f;
    constexpr float kEditWidth = 74.0f; // with the space after it
    constexpr float kCopyWidth = 50.0f;
    constexpr int kCopiedTime = 1500; // milliseconds

} // namespace

std::string count(unsigned number, const char* noun)
{
    return grouped(number) + " " + noun + (number == 1 ? "" : "s");
}

ProblemsPopup::ProblemsPopup(Context& context)
    : Popup(context)
{
    update();
}

float ProblemsPopup::preferredHeight() const
{
    return std::min(kMaxHeight, bottom_) + kFooter;
}

void ProblemsPopup::refresh()
{
    if (copiedAt_ != 0 && visage::time::milliseconds() - copiedAt_ > kCopiedTime) {
        copiedAt_ = 0;
        redraw();
    }
    if (instrument_ == context_.instrument)
        return;
    update();
    if (lines_.empty()) {
        context_.overlay->close(true);
        return;
    }
    context_.overlay->resizePopup(preferredHeight());
    layout(); // the height can be the same
    redraw();
}

void ProblemsPopup::update()
{
    instrument_ = context_.instrument;
    lines_.clear();
    text_.clear();
    separator_ = 0.0f;
    copiedAt_ = 0;
    bottom_ = kPadding;

    const auto& problems = instrument_->problems;
    if (!problems.empty()) {
        add(count(instrument_->numProblems, "problem"), Style::Heading);
        for (const std::string& problem : problems)
            add(problem, Style::Item);
        const auto shown = static_cast<uint32_t>(problems.size());
        if (instrument_->numProblems > shown)
            add("And " + grouped(instrument_->numProblems - shown) + " more", Style::Text);
    }

    std::string opcodes;
    for (const std::string& opcode : instrument_->unsupportedOpcodes) {
        if (!opcodes.empty())
            opcodes += ", ";
        opcodes += opcode;
    }
    if (!opcodes.empty()) {
        const auto number = static_cast<unsigned>(instrument_->unsupportedOpcodes.size());
        if (!lines_.empty()) {
            separator_ = bottom_ + kGap * 0.5f;
            bottom_ += 2.0f * kGap;
        }
        add(count(number, "unsupported opcode") + (number == 1 ? ", which is ignored" : ", which are ignored"), Style::Heading);
        add(opcodes, Style::Text);
    }
    bottom_ += kPadding - kGap;
}

void ProblemsPopup::add(const std::string& text, Style style)
{
    text_ += (style == Style::Item ? "- " : "") + text + "\n";
    const visage::Font textFont = font(style == Style::Heading ? Weight::Medium : Weight::Regular, 12, 2.0f);
    const float indent = style == Style::Item ? kIndent : 0.0f;
    bool first = true;
    for (std::string& line : wrap(text, textFont, kWidth - 2 * kMargin - indent)) {
        lines_.push_back({ std::move(line), style, bottom_, first });
        bottom_ += kLineHeight;
        first = false;
    }
    bottom_ += kGap;
}

float ProblemsPopup::viewHeight() const
{
    return h() - kFooter;
}

void ProblemsPopup::layout()
{
    scroller_.setSizes(bottom_, viewHeight());
}

void ProblemsPopup::paint(Canvas& canvas)
{
    paintPopupBox(canvas);
    const float view = viewHeight();
    canvas.saveState();
    canvas.trimClampBounds(1, 1, w() - 2, view - 1);
    for (const Line& line : lines_) {
        const float y = line.top - scroller_.position();
        if (y + kLineHeight < 0.0f || y > view)
            continue;
        const bool heading = line.style == Style::Heading;
        const float left = kMargin + (line.style == Style::Item ? kIndent : 0.0f);
        if (line.style == Style::Item && line.first) {
            canvas.setColor(theme().warning);
            canvas.circle(kMargin, y + 0.5f * (kLineHeight - kMarkSize), kMarkSize);
        }
        canvas.setColor(heading ? theme().text : theme().popupLabel);
        drawText(canvas, line.text, heading ? Weight::Medium : Weight::Regular, 12, Align::kLeft, left, y, w() - kMargin - left, kLineHeight);
    }
    if (separator_ > 0.0f) {
        canvas.setColor(theme().popupBorder);
        canvas.fill(kMargin, separator_ - scroller_.position(), w() - 2 * kMargin, 1);
    }
    scroller_.paint(canvas, theme(), w());
    canvas.restoreState();

    canvas.setColor(theme().popupBorder);
    canvas.fill(1, view, w() - 2, 1);
    canvas.setColor(hoveredAction_ == Action::Edit ? theme().text : theme().accent);
    drawText(canvas, "Edit file", Weight::Regular, 12, Align::kLeft, kMargin, view, kEditWidth, kFooter);
    canvas.setColor(hoveredAction_ == Action::Copy ? theme().text : theme().accent);
    drawText(canvas, copiedAt_ != 0 ? "Copied" : "Copy", Weight::Regular, 12, Align::kLeft, kMargin + kEditWidth, view, kCopyWidth, kFooter);
}

ProblemsPopup::Action ProblemsPopup::actionAt(Point point) const
{
    const float x = point.x - kMargin;
    if (point.y < viewHeight() || point.y >= h() || x < 0.0f || x >= kEditWidth + kCopyWidth)
        return Action::None;
    return x < kEditWidth ? Action::Edit : Action::Copy;
}

void ProblemsPopup::copy()
{
    setClipboardText(text_);
    copiedAt_ = visage::time::milliseconds();
    redraw();
}

void ProblemsPopup::hoverMoved(Point point)
{
    const Action action = actionAt(point);
    if (action != hoveredAction_)
        redraw();
    hoveredAction_ = action;
}

void ProblemsPopup::hoverChanged()
{
    if (!hovered())
        hoveredAction_ = Action::None;
}

void ProblemsPopup::mouseDown(const MouseEvent& event)
{
    if (!event.isLeftButton())
        return;
    const Point point = at(event);
    switch (actionAt(point)) {
    case Action::Edit:
        openInEditor(context_.host.file(FileKind::Sfz));
        break;
    case Action::Copy:
        copy();
        break;
    case Action::None:
        if (point.y < viewHeight() && scroller_.press(point, w()))
            redraw();
        break;
    }
}

void ProblemsPopup::mouseDrag(const MouseEvent& event)
{
    if (scroller_.drag(at(event)))
        redraw();
}

bool ProblemsPopup::mouseWheel(const MouseEvent& event)
{
    if (scroller_.wheel(event))
        redraw();
    return true;
}

bool ProblemsPopup::keyPress(const visage::KeyEvent& event)
{
    const float page = viewHeight() - kLineHeight;
    float distance = 0.0f;
    switch (event.keyCode()) {
    case visage::KeyCode::C:
        if (!event.isMainModifier())
            return false;
        copy();
        return true;
    case visage::KeyCode::Up:
        distance = -kLineHeight;
        break;
    case visage::KeyCode::Down:
        distance = kLineHeight;
        break;
    case visage::KeyCode::PageUp:
        distance = -page;
        break;
    case visage::KeyCode::PageDown:
        distance = page;
        break;
    case visage::KeyCode::Home:
        distance = -bottom_;
        break;
    case visage::KeyCode::End:
        distance = bottom_;
        break;
    default:
        return false;
    }
    if (scroller_.scroll(distance))
        redraw();
    return true;
}

} // namespace sfizz2
