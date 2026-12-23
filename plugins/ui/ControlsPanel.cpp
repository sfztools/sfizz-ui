// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Files.h"
#include "Panels.h"
#include "embedded/sfizz2_resources.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

// Visage keeps its own copy for itself
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb/stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace sfizz2 {

/// Image of the instrument
struct ControlsPanel::Background {
    std::string data;
    int width = 0;
    int height = 0;
    float brightness = 0.0f; // from 0 to 1

    explicit Background(std::string contents)
        : data(std::move(contents))
    {
        int channels = 0;
        const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
        const int size = static_cast<int>(data.size());
        unsigned char* pixels = size > 0 ? stbi_load_from_memory(bytes, size, &width, &height, &channels, 4) : nullptr;
        if (!pixels) {
            width = height = 0;
            return;
        }

        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        double sum = 0.0, opacity = 0.0;
        for (size_t i = 0; i < count; ++i) {
            const unsigned char* p = pixels + 4 * i;
            sum += (0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]) * p[3];
            opacity += p[3];
        }
        if (opacity > 0.0)
            brightness = static_cast<float>(sum / (255.0 * opacity));
        stbi_image_free(pixels);
    }

    bool valid() const { return width > 0; }

    /// Opacity of the background color over the image, so that the text stays
    /// readable: darker with a dark theme, and brighter with a bright one
    float shade(uint32_t backgroundColor) const
    {
        const auto part = [backgroundColor](int shift) { return static_cast<float>((backgroundColor >> shift) & 0xff) / 255.0f; };
        const bool dark = 0.299f * part(16) + 0.587f * part(8) + 0.114f * part(0) < 0.5f;
        const float contrast = dark ? brightness : 1.0f - brightness;
        constexpr float wanted = 0.16f;
        return contrast > wanted ? 1.0f - wanted / contrast : 0.0f;
    }
};

ControlsPanel::ControlsPanel(Context& context)
    : Widget(context)
{
}

ControlsPanel::~ControlsPanel() = default;

void ControlsPanel::refresh()
{
    if (instrument_ != context_.instrument)
        instrumentChanged();
    for (const auto& slider : sliders_)
        slider->refresh();
}

void ControlsPanel::instrumentChanged()
{
    const std::shared_ptr<const InstrumentDescription> previous = std::exchange(instrument_, context_.instrument);
    const InstrumentDescription& instrument = *instrument_;

    sliders_.clear();
    std::vector<int> controllers;
    for (int cc = 0; cc < kNumCCs; ++cc) {
        if (isInstrumentControl(instrument, cc))
            controllers.push_back(cc);
    }
    const bool few = controllers.size() <= 12;
    for (int cc : controllers) {
        const auto index = static_cast<size_t>(cc);
        const std::string number = "CC " + std::to_string(cc);
        const std::string& label = instrument.ccLabel[index];
        sliders_.push_back(std::make_unique<Slider>(context_, SliderSpec {
                                                                  SliderSpec::Kind::Controller,
                                                                  paramOfController(cc),
                                                                  label.empty() ? number : label,
                                                                  label.empty() ? number : label + " (" + number + ")",
                                                                  few ? 84.0f : 78.0f,
                                                                  56.0f,
                                                                  std::clamp(instrument.ccDefault[index], 0.0f, 1.0f),
                                                              }));
        addChild(sliders_.back().get());
        sliders_.back()->onEditOther = [this, i = sliders_.size() - 1](int step) { editValue(static_cast<int>(i) + step); };
    }

    const auto images = [](const InstrumentDescription& d) { return std::tie(d.rootPath, d.image_controls, d.image); };
    if (!previous || images(*previous) != images(instrument)) {
        std::unique_ptr<Background> background;
        for (const std::string& image : { instrument.image_controls, instrument.image }) {
            if (!background && !image.empty())
                background = std::make_unique<Background>(readFile(joinPath(instrument.rootPath, image)));
            if (background && !background->valid())
                background.reset();
        }
        background_ = std::move(background);
    }

    scroller_ = {};
    layout();
    redraw();
}

void ControlsPanel::editValue(int index)
{
    if (index < 0 || index >= static_cast<int>(sliders_.size()))
        return;
    Slider& slider = *sliders_[static_cast<size_t>(index)];
    const float top = slider.y() / context_.zoom + scroller_.position();
    scroller_.show(top - 4, top + slider.h() + 4);
    layout();
    slider.editValue();
    redraw();
}

void ControlsPanel::layout()
{
    if (sliders_.empty())
        return;
    const bool few = sliders_.size() <= 12;
    const int columns = few ? 2 : 3;
    const float gap = few ? 40.0f : 20.0f;
    const int rows = (static_cast<int>(sliders_.size()) + columns - 1) / columns;
    // Rows spread out in a window higher than usual
    const float usual = few ? 42.0f : 24.0f;
    const float row = std::clamp((h() - 8) / static_cast<float>(rows), usual, few ? 60.0f : 36.0f);
    const float content = row * static_cast<float>(rows);

    scroller_.setSizes(content + 8, h());
    const float top = scroller_.needed() ? 4 - scroller_.position() : (h() - content) * 0.5f;
    const float width = (w() - 40 - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    for (size_t i = 0; i < sliders_.size(); ++i) {
        const auto [line, column] = std::div(static_cast<int>(i), columns);
        sliders_[i]->place(20 + static_cast<float>(column) * (width + gap), top + static_cast<float>(line) * row, width + 8, row);
        sliders_[i]->wheelEnabled = !scroller_.needed();
    }
}

void ControlsPanel::paint(Canvas& canvas)
{
    if (background_) {
        // As large as possible, but not enlarged
        const float width = static_cast<float>(background_->width);
        const float height = static_cast<float>(background_->height);
        const float scale = std::min({ 1.0f, w() / width, h() / height });
        const float left = (w() - width * scale) * 0.5f;
        const float top = (h() - height * scale) * 0.5f;
        canvas.setColor(0xffffffff);
        canvas.image(reinterpret_cast<const unsigned char*>(background_->data.data()), static_cast<int>(background_->data.size()),
            left, top, width * scale, height * scale);
        const auto alpha = static_cast<uint32_t>(std::lround(background_->shade(theme().background) * 255.0f));
        canvas.setColor((alpha << 24) | (theme().background & 0xffffff));
        canvas.fill(left, top, width * scale, height * scale);
    } else {
        canvas.setColor(0x0d000000 | (theme().text & 0xffffff));
        canvas.image(resources::flask_png, (w() - 270) * 0.5f, (h() - 270) * 0.5f, 270, 270);
    }
    scroller_.paint(canvas, theme(), w());
}

void ControlsPanel::mouseDown(const MouseEvent& event)
{
    if (scroller_.press(at(event), w())) {
        layout();
        redraw();
    }
}

void ControlsPanel::mouseDrag(const MouseEvent& event)
{
    if (scroller_.drag(at(event))) {
        layout();
        redraw();
    }
}

void ControlsPanel::mouseUp(const MouseEvent&)
{
    scroller_.release();
}

bool ControlsPanel::mouseWheel(const MouseEvent& event)
{
    if (!scroller_.wheel(event))
        return false;
    layout();
    redraw();
    return true;
}

} // namespace sfizz2
