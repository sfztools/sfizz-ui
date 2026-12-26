// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "../platform/Desktop.h"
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

namespace {

    constexpr float kValueWidth = 68.0f;
    constexpr float kLabelMargin = 12.0f;

    /// Covers the controls of the previous instrument while another loads
    class Veil final : public Widget {
    public:
        using Widget::Widget;

    private:
        void paint(Canvas& canvas) override
        {
            canvas.setColor(0x99000000 | (theme().background & 0xffffff));
            canvas.fill(0, 0, w(), h());
        }
    };

} // namespace

// --- StatusPanel

StatusPanel::StatusPanel(Context& context)
    : Widget(context)
{
}

void StatusPanel::refresh()
{
    const std::string file = context_.host.file(FileKind::Sfz);
    if (status_ == context_.status && file == file_)
        return;
    status_ = context_.status;
    file_ = file;
    update();
}

void StatusPanel::update()
{
    exists_ = !file_.empty() && fileExists(file_);
    buttons_.clear();
    const auto add = [this](const char* text, std::function<void()> action) {
        buttons_.push_back(std::make_unique<TextButton>(context_, text, 13, std::move(action)));
        addChild(buttons_.back().get());
    };
    if (status_ == InstrumentStatus::None) {
        add("Browse instruments", [this] { context_.showBrowser(); });
        add("Open a file\u2026", [this] { context_.chooseFile(FileKind::Sfz); });
    } else {
        if (exists_)
            add("Edit in text editor", [this] { openInEditor(file_); });
        else
            add("Find the file\u2026", [this] { context_.chooseFile(FileKind::Sfz); });
        add("Try again", [this] {
            exists_ = fileExists(file_);
            context_.host.setFile(FileKind::Sfz, file_);
        });
        add("Choose another", [this] { context_.showBrowser(); });
    }
    layout();
    redraw();
}

float StatusPanel::top() const
{
    return std::round(h() * 0.5f) - (status_ == InstrumentStatus::None ? 61 : 51);
}

void StatusPanel::layout()
{
    constexpr float gap = 8.0f;
    float width = -gap;
    for (const auto& button : buttons_)
        width += button->preferredWidth() + gap;
    float x = std::round((w() - width) * 0.5f);
    for (const auto& button : buttons_) {
        button->place(x, top() + (status_ == InstrumentStatus::None ? 59 : 72), button->preferredWidth(), 30);
        x += button->preferredWidth() + gap;
    }
}

void StatusPanel::paint(Canvas& canvas)
{
    const auto line = [&](const std::string& text, Weight weight, float size, uint32_t color, float y) {
        canvas.setColor(color);
        drawElidedText(canvas, text, weight, size, Align::kCenter, 20, top() + y, w() - 40, 20);
    };
    if (status_ == InstrumentStatus::None) {
        line("No instrument loaded", Weight::SemiBold, 15, theme().text, 0);
        line("The keys play a test tone.", Weight::Regular, 13, theme().secondaryText, 21);
        line("or drop an .sfz file here", Weight::Regular, 13, theme().secondaryText, 102);
    } else {
        line("Can\u2019t open " + stemOf(file_), Weight::SemiBold, 15, theme().warning, 0);
        line(exists_ ? "There is nothing to play in this file, or it can\u2019t be read." : "The file is no longer there. It may have been moved or renamed.",
            Weight::Regular, 13, theme().label, 21);
        line(file_, Weight::Regular, 12, theme().secondaryText, 38);
    }
}

// --- ControlsPanel

ControlsPanel::ControlsPanel(Context& context)
    : Widget(context)
    , status_(context)
    , veil_(std::make_unique<Veil>(context))
{
    addChild(status_, false);
    addChild(veil_.get(), false);
    veil_->setOnTop(true);
}

ControlsPanel::~ControlsPanel() = default;

void ControlsPanel::refresh()
{
    if (instrument_ != context_.instrument)
        instrumentChanged();
    const bool loaded = context_.status == InstrumentStatus::Loaded;
    for (const auto& slider : sliders_) {
        slider->setVisible(loaded);
        slider->refresh();
    }
    if (!loaded)
        status_.refresh();
    status_.setVisible(!loaded);
    veil_->setVisible(context_.loading);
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
    columns_ = controllers.size() <= 8 ? 1 : controllers.size() <= 12 ? 2
                                                                      : 3;
    longestLabel_ = 0.0f;
    for (int cc : controllers) {
        const auto index = static_cast<size_t>(cc);
        const std::string number = "CC " + std::to_string(cc);
        const std::string& label = instrument.ccLabel[index];
        SliderSpec spec { SliderSpec::Kind::Controller, paramOfController(cc), label.empty() ? number : label, "",
            labelWidth(), kValueWidth, std::clamp(instrument.ccDefault[index], 0.0f, 1.0f) };
        if (!label.empty() && columns_ < 3)
            spec.detail = number;
        else if (!label.empty())
            spec.labelTooltip.append(label).append(", ").append(number);
        if (sliders_.size() % static_cast<size_t>(columns_) == 0)
            longestLabel_ = std::max(longestLabel_, std::min(textWidth(spec.label, font(Weight::Regular, 13, 2.0f)), labelWidth() - kLabelMargin));
        sliders_.push_back(std::make_unique<Slider>(context_, std::move(spec)));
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

float ControlsPanel::labelWidth() const
{
    return columns_ == 1 ? 180.0f : columns_ == 2 ? 112.0f
                                                  : 84.0f;
}

void ControlsPanel::layout()
{
    status_.place(0, 0, w(), h());
    veil_->place(0, 0, w(), h());
    if (sliders_.empty())
        return;
    // With three columns, the last row is close to the edge without scrolling in
    // the smallest window
    const bool dense = columns_ == 3;
    const float gap = dense ? 20.0f : 32.0f;
    const float row = dense ? 26.0f : 36.0f;
    const int rows = (static_cast<int>(sliders_.size()) + columns_ - 1) / columns_;
    scroller_.setSizes(row * static_cast<float>(rows) + (dense ? 6 : 16), h());
    const float top = (dense ? 3.0f : 8.0f) - scroller_.position();

    // A single column doesn't need the whole width
    const float total = columns_ == 1 ? std::min(w() - 40, 620.0f) : w() - 40;
    float left = 20.0f;
    if (!dense) {
        // Centered on what is visible, from the longest name to the widest value
        const float value = textWidth("127", font(Weight::Medium, 13, 2.0f));
        const float margin = labelWidth() - kLabelMargin - longestLabel_;
        left = std::round((w() - margin - (total + 8 - kValueWidth + kLabelMargin + value)) * 0.5f);
    }
    const float width = (total - gap * static_cast<float>(columns_ - 1)) / static_cast<float>(columns_);
    for (size_t i = 0; i < sliders_.size(); ++i) {
        const int index = static_cast<int>(i);
        const int line = dense ? index % rows : index / columns_;
        const int column = dense ? index / rows : index % columns_;
        sliders_[i]->place(left + static_cast<float>(column) * (width + gap), top + static_cast<float>(line) * row, width + 8, row);
        sliders_[i]->wheelEnabled = !scroller_.needed();
    }
}

void ControlsPanel::paint(Canvas& canvas)
{
    const bool loaded = context_.status == InstrumentStatus::Loaded;
    if (background_ && loaded) {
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
    if (loaded)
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
