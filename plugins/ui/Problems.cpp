// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Problems.h"
#include <algorithm>

namespace sfizz2 {

namespace {

    constexpr float kPadding = 12.0f;
    constexpr float kMargin = 16.0f; // on the left and the right
    constexpr float kLineHeight = 17.0f;
    constexpr float kGap = 6.0f; // between problems
    constexpr float kMaxHeight = 360.0f;

} // namespace

ProblemsPopup::ProblemsPopup(Context& context)
    : Popup(context)
{
    update();
}

float ProblemsPopup::preferredHeight() const
{
    return std::min(kMaxHeight, bottom_);
}

void ProblemsPopup::refresh()
{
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
    bottom_ = kPadding;

    const auto& problems = instrument_->problems;
    if (!problems.empty()) {
        add("Problems", true);
        for (const std::string& problem : problems)
            add(problem);
        const auto shown = static_cast<uint32_t>(problems.size());
        if (instrument_->numProblems > shown)
            add("And " + grouped(instrument_->numProblems - shown) + " more");
    }

    std::string opcodes;
    for (const std::string& opcode : instrument_->unsupportedOpcodes) {
        if (!opcodes.empty())
            opcodes += ", ";
        opcodes += opcode;
    }
    if (!opcodes.empty()) {
        add("Unsupported opcodes, which are ignored", true);
        add(opcodes);
    }
    bottom_ += kPadding - kGap;
}

void ProblemsPopup::add(const std::string& text, bool heading)
{
    if (heading && !lines_.empty())
        bottom_ += kGap;
    const visage::Font textFont = font(heading ? Weight::Medium : Weight::Regular, 12, 2.0f);
    for (std::string& line : wrap(text, textFont, kWidth - 2 * kMargin)) {
        lines_.push_back({ std::move(line), heading, bottom_ });
        bottom_ += kLineHeight;
    }
    bottom_ += kGap;
}

void ProblemsPopup::layout()
{
    scroller_.setSizes(bottom_, h());
}

void ProblemsPopup::paint(Canvas& canvas)
{
    paintPopupBox(canvas);
    canvas.saveState();
    canvas.trimClampBounds(1, 1, w() - 2, h() - 2);
    for (const Line& line : lines_) {
        const float y = line.top - scroller_.position();
        if (y + kLineHeight < 0.0f || y > h())
            continue;
        canvas.setColor(line.heading ? theme().text : theme().popupLabel);
        drawText(canvas, line.text, line.heading ? Weight::Medium : Weight::Regular, 12, Align::kLeft, kMargin, y, w() - 2 * kMargin, kLineHeight);
    }
    scroller_.paint(canvas, theme(), w());
    canvas.restoreState();
}

void ProblemsPopup::mouseDown(const MouseEvent& event)
{
    if (event.isLeftButton() && scroller_.press(at(event), w()))
        redraw();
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

} // namespace sfizz2
