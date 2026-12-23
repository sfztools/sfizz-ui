// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Editor.h"
#include "Desktop.h"
#include "Files.h"
#include "Panels.h"
#include <visage/app.h>
#include <algorithm>
#include <cmath>

namespace sfizz2 {

namespace {

    constexpr float kWidth = 775.0f;
    constexpr float kHeight = 515.0f;
    constexpr float kTitleHeight = 48.0f;
    constexpr float kOutputHeight = 40.0f;
    constexpr float kStripHeight = 32.0f;
    constexpr float kKeyboardHeight = 76.0f;
    constexpr int kTooltipDelay = 600; // milliseconds

    class Tooltip final : public Widget {
    public:
        explicit Tooltip(Context& context)
            : Widget(context)
        {
            setIgnoresMouseEvents(true, false);
            setOnTop(true);
        }

        void show(const std::string& text, Point anchor, float anchorHeight, float parentWidth, float parentHeight)
        {
            if (isVisible() && text == text_)
                return;
            text_ = text;
            const float width = textWidth(text, font(Weight::Regular, 12, 2.0f)) + 17;
            const float left = std::clamp(anchor.x, 4.0f, std::max(4.0f, parentWidth - width - 4));
            const float below = anchor.y + anchorHeight + 4;
            place(left, below + 24 < parentHeight ? below : anchor.y - 28, width, 24);
            setVisible(true);
            redraw();
        }

    private:
        void paint(Canvas& canvas) override
        {
            canvas.setColor(theme().popupBorder);
            canvas.fill(0, 0, w(), h());
            canvas.setColor(theme().popup);
            canvas.fill(1, 1, w() - 2, h() - 2);
            canvas.setColor(theme().text);
            drawText(canvas, text_, Weight::Regular, 12, Align::kLeft, 8, 0, w() - 8, h());
        }

        std::string text_;
    };

    /// Closes with a click or Escape
    class Message final : public Popup {
    public:
        Message(Context& context, std::vector<std::string> lines)
            : Popup(context)
            , lines_(std::move(lines))
        {
        }
        static float heightFor(size_t numLines) { return static_cast<float>(numLines) * 20.0f + 28.0f; }

    private:
        void paint(Canvas& canvas) override
        {
            paintBackground(canvas);
            float y = 14;
            for (const std::string& line : lines_) {
                canvas.setColor(&line == &lines_.front() ? theme().text : theme().popupLabel);
                drawText(canvas, line, &line == &lines_.front() ? Weight::Medium : Weight::Regular, 13, Align::kCenter, 0, y, w(), 20);
                y += 20;
            }
        }
        void mouseDown(const MouseEvent&) override { context_.overlay->close(); }

        const std::vector<std::string> lines_;
    };

    /// Everything in the window
    class Root final : public visage::Frame, private visage::EventTimer {
    public:
        Root(EditorHost& host, EditorState& state, DeviceSettings* devices)
            : context_(host, state, devices)
            , overlay_(prepare(context_))
            , title_(context_)
            , output_(context_)
            , controls_(context_)
            , settings_(context_, Page::Settings)
            , devices_(devices ? std::make_unique<SettingsPanel>(context_, Page::Devices) : nullptr)
            , strip_(context_)
            , keyboard_(context_)
            , info_(context_)
            , tooltip_(context_)
        {
            context_.overlay = &overlay_;
            context_.chooseFile = [this](FileKind kind) { chooseFile(kind); };
            context_.createInstrument = [this] { createInstrument(); };
            context_.chooseUserFolder = [this] { chooseUserFolder(); };
            context_.showPage = [this](Page page) { showPage(page); };
            context_.showInfo = [this](bool visible) { info_.setVisible(visible); };
            context_.setZoom = [this](int zoom) { setZoom(zoom); };
            context_.setTheme = [this](const std::string& name) { setTheme(name); };

            addChild(title_);
            addChild(output_);
            addChild(controls_, state.page == Page::Controls);
            addChild(settings_, state.page == Page::Settings);
            if (devices_)
                addChild(*devices_, state.page == Page::Devices);
            addChild(strip_);
            addChild(keyboard_);
            addChild(overlay_, false);
            addChild(info_, false);
            addChild(tooltip_, false);
            updatePalette();
            setPalette(&palette_);
            refresh();
            startTimer(30);
        }

        std::function<void()> onZoom;
        std::function<void()> onTimer;
        std::function<void*()> nativeWindow;

        void draw(Canvas& canvas) override
        {
            canvas.setColor(context_.theme.background);
            canvas.fill(0, 0, width(), height());
        }

        void resized() override
        {
            overlay_.close(true);
            layout();
        }

        bool receivesDragDropFiles() override { return true; }
        std::string dragDropFileExtensionRegex() override { return ".*"; } // checked when dropped
        void dropFiles(const std::vector<std::string>& paths) override
        {
            for (const std::string& path : paths) {
                const FileKind kind = hasExtension(path, ".scl") ? FileKind::Scala
                    : hasExtension(path, ".kbm")                 ? FileKind::Kbm
                                                                 : FileKind::Sfz;
                if (context_.host.hasFile(kind))
                    context_.host.setFile(kind, path);
            }
        }

    private:
        static Context& prepare(Context& context)
        {
            if (context.state.zoom == 0)
                context.state.zoom = defaultZoom();
            context.zoom = static_cast<float>(context.state.zoom) / 100.0f;
            context.theme = Theme::load(Theme::currentName());
            context.instrument = context.host.description();
            return context;
        }

        void timerCallback() override
        {
            if (dialog_) {
                // The host can close the window during a dialog of Windows
                const std::weak_ptr<bool> alive = aliveToken();
                const bool open = dialog_->update();
                if (alive.expired())
                    return;
                if (!open) {
                    if (dialog_->unavailable())
                        showMessage({ "There is no file dialog on this system.", "Install xdg-desktop-portal, zenity or kdialog,", "or drop a file on this window." });
                    dialog_.reset();
                }
            }
            if (onTimer)
                onTimer();
            refresh();
        }

        void refresh()
        {
            context_.instrument = context_.host.description();
            overlay_.refresh();
            const bool hadStrip = strip_.isVisible();
            for (Widget* widget : std::initializer_list<Widget*> { &title_, &output_, &controls_, &settings_, &strip_, &keyboard_ })
                widget->refresh();
            if (devices_ && devices_->isVisible())
                devices_->refresh();
            if (strip_.empty() == hadStrip)
                layout();
            updateTooltip();
        }

        void updateTooltip()
        {
            Widget* widget = context_.hovered;
            const bool ready = widget && visage::time::milliseconds() - context_.hoveredSince > kTooltipDelay;
            const std::string text = ready ? widget->tooltip() : "";
            if (text.empty())
                tooltip_.setVisible(false);
            else
                tooltip_.show(text, widget->origin(), widget->h(), width() / context_.zoom, height() / context_.zoom);
        }

        void layout()
        {
            const float w = width() / context_.zoom;
            const float h = height() / context_.zoom;
            const float strip = strip_.empty() ? 0.0f : kStripHeight;
            const float top = kTitleHeight + kOutputHeight;
            strip_.setVisible(!strip_.empty());
            title_.place(0, 0, w, kTitleHeight);
            output_.place(0, kTitleHeight, w, kOutputHeight);
            controls_.place(0, top, w, h - top - strip - kKeyboardHeight);
            settings_.place(0, top, w, h - top - strip - kKeyboardHeight);
            if (devices_)
                devices_->place(0, top, w, h - top - strip - kKeyboardHeight);
            strip_.place(0, h - kKeyboardHeight - strip, w, kStripHeight);
            keyboard_.place(0, h - kKeyboardHeight, w, kKeyboardHeight);
            overlay_.place(0, 0, w, h);
            info_.place(w - 20 - InfoPanel::kWidth, kTitleHeight - 6, InfoPanel::kWidth, InfoPanel::kHeight);
        }

        void updatePalette()
        {
            using visage::TextEditor;
            const Theme& theme = context_.theme;
            palette_.setColor(TextEditor::TextEditorBackground, visage::Color(theme.background));
            palette_.setColor(TextEditor::TextEditorBorder, visage::Color(theme.accent));
            palette_.setColor(TextEditor::TextEditorText, visage::Color(theme.text));
            palette_.setColor(TextEditor::TextEditorCaret, visage::Color(theme.text));
            palette_.setColor(TextEditor::TextEditorSelection, visage::Color(theme.popupBorder));
            palette_.setValue(TextEditor::TextEditorRounding, 0.0f);
        }

        void showMessage(std::vector<std::string> lines)
        {
            const float width = 320.0f;
            const float height = Message::heightFor(lines.size());
            overlay_.open(std::make_unique<Message>(context_, std::move(lines)),
                std::round((overlay_.w() - width) * 0.5f), std::round((overlay_.h() - height) * 0.4f), width, height);
        }

        // --- Actions

        void showPage(Page page)
        {
            context_.state.page = page;
            controls_.setVisible(page == Page::Controls);
            settings_.setVisible(page == Page::Settings);
            if (devices_)
                devices_->setVisible(page == Page::Devices);
            redrawAll();
        }

        void setZoom(int zoom)
        {
            context_.state.zoom = zoom;
            context_.zoom = static_cast<float>(zoom) / 100.0f;
            onZoom();
            // Even if the host keeps the same size
            layout();
            redrawAll();
        }

        void setTheme(const std::string& name)
        {
            Theme::setCurrentName(name);
            context_.theme = Theme::load(name);
            updatePalette();
            redrawAll();
        }

        void openDialog(FileDialog::Kind kind, const char* title, const std::string& current, const char* extension,
            std::function<void(const std::string&)> done)
        {
            FileDialog::Request request;
            request.kind = kind;
            request.title = title;
            request.folder = current.empty() ? userFolder() : folderOf(current);
            request.extension = extension;
            request.window = nativeWindow();
            dialog_.reset(); // closes the previous one
            dialog_ = std::make_unique<FileDialog>(request, std::move(done));
        }

        void chooseFile(FileKind kind)
        {
            static constexpr const char* titles[kNumFiles] = { "Load SFZ file", "Load Scala file", "Load keyboard mapping" };
            static constexpr const char* extensions[kNumFiles] = { "sfz", "scl", "kbm" };
            const auto index = static_cast<size_t>(kind);
            openDialog(FileDialog::Kind::Open, titles[index], context_.host.file(kind), extensions[index],
                [this, kind](const std::string& path) { context_.host.setFile(kind, path); });
        }

        void createInstrument()
        {
            openDialog(FileDialog::Kind::Save, "Create SFZ file", context_.host.file(FileKind::Sfz), "sfz",
                [this](const std::string& chosen) {
                    const std::string path = hasExtension(chosen, ".sfz") ? chosen : chosen + ".sfz";
                    if (!sfizz2::createInstrument(path))
                        return;
                    context_.host.setFile(FileKind::Sfz, path);
                    openInEditor(path);
                });
        }

        void chooseUserFolder()
        {
            openDialog(FileDialog::Kind::Folder, "Choose your SFZ folder", "", "", [](const std::string& path) { setUserFolder(path); });
        }

        Context context_;
        visage::Palette palette_;
        Overlay overlay_;
        TitleBar title_;
        OutputRow output_;
        ControlsPanel controls_;
        SettingsPanel settings_;
        std::unique_ptr<SettingsPanel> devices_; // or null
        KeyswitchStrip strip_;
        Keyboard keyboard_;
        InfoPanel info_;
        Tooltip tooltip_;
        std::unique_ptr<FileDialog> dialog_;
    };

} // namespace

struct Editor::Impl {
    Impl(EditorHost& host, EditorState& state, DeviceSettings* devices)
        : state(state)
        , root(host, state, devices)
    {
    }

    float zoom() const { return static_cast<float>(state.zoom) / 100.0f; }

    EditorState& state;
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

Editor::Editor(EditorHost& host, EditorState& state, DeviceSettings* devices)
    : impl_(std::make_unique<Impl>(host, state, devices))
{
    visage::ApplicationWindow& window = impl_->window;
    window.addChild(impl_->root);
    window.onResize() += [this] {
        impl_->root.setBounds(0, 0, impl_->window.width(), impl_->window.height());
    };
    const auto applyZoom = [this] {
        const float zoom = impl_->zoom();
        impl_->window.setMinimumDimensions(kWidth * zoom, kHeight * zoom);
        impl_->window.setWindowDimensions(visage::Dimension::logicalPixels(kWidth * zoom), visage::Dimension::logicalPixels(kHeight * zoom));
    };
    applyZoom();
    window.onWindowContentsResized() += [this] {
        if (onResizeRequest)
            onResizeRequest();
    };
    impl_->root.onZoom = applyZoom;
    impl_->root.onTimer = [this] {
        if (onTimer)
            onTimer();
    };
    impl_->root.nativeWindow = [this] { return nativeWindow(); };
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

bool Editor::open(const std::string& title)
{
    impl_->window.setTitle(title);
    impl_->window.show();
    return impl_->window.window() != nullptr;
}

void Editor::run()
{
    impl_->window.runEventLoop();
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
    width = std::max(width, static_cast<uint32_t>(kWidth * impl_->zoom()));
    height = std::max(height, static_cast<uint32_t>(kHeight * impl_->zoom()));
#else
    impl_->window.adjustWindowDimensions(&width, &height, true, true);
#endif
}

uint32_t Editor::width() const
{
#ifdef __APPLE__
    return static_cast<uint32_t>(std::lround(impl_->window.width()));
#else
    return static_cast<uint32_t>(impl_->window.nativeWidth());
#endif
}

uint32_t Editor::height() const
{
#ifdef __APPLE__
    return static_cast<uint32_t>(std::lround(impl_->window.height()));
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

} // namespace sfizz2
