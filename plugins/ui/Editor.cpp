// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Editor.h"
#include "../platform/Desktop.h"
#include "ComputerKeyboard.h"
#include "Files.h"
#include "InstrumentLibrary.h"
#include "Panels.h"
#include <visage/app.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace sfizz2 {

namespace {

    constexpr float kWidth = 775.0f;
    constexpr float kHeight = 515.0f;
    constexpr float kTitleHeight = 48.0f;
    constexpr float kOutputHeight = 40.0f;
    constexpr float kKeyboardHeight = 76.0f;
    constexpr int kTooltipDelay = 600; // milliseconds
    constexpr int kLoadingDelay = 150; // before telling it

    class Tooltip final : public Widget {
    public:
        explicit Tooltip(Context& context)
            : Widget(context)
        {
            setIgnoresMouseEvents(true, false);
            setOnTop(true);
        }

        /// @param area what it is about, in the window
        void show(const std::string& text, const visage::Bounds& area, float parentWidth, float parentHeight)
        {
            if (isVisible() && text == text_ && area.topLeft() == anchor_)
                return;
            text_ = text;
            anchor_ = area.topLeft();
            const float width = std::min(textWidth(text, font(Weight::Regular, 12, 2.0f)) + 17, parentWidth - 8);
            const float left = std::clamp(area.x(), 4.0f, std::max(4.0f, parentWidth - width - 4));
            const float below = area.bottom() + 4;
            place(left, below + 24 < parentHeight ? below : area.y() - 28, width, 24);
            setVisible(true);
            redraw();
        }

    private:
        void paint(Canvas& canvas) override
        {
            paintPopupBox(canvas);
            canvas.setColor(theme().text);
            drawElidedText(canvas, text_, Weight::Regular, 12, Align::kLeft, 8, 0, w() - 15, h());
        }

        std::string text_;
        Point anchor_;
    };

    /// Covers the window while the user drags a file over it
    class DropTarget final : public Widget {
    public:
        explicit DropTarget(Context& context)
            : Widget(context)
        {
            setIgnoresMouseEvents(true, false);
            setOnTop(true);
        }

        void show(const std::string& text)
        {
            text_ = text;
            setVisible(true);
            redraw();
        }

    private:
        void paint(Canvas& canvas) override
        {
            canvas.setColor(0xd1000000 | (theme().dropShade & 0xffffff));
            canvas.fill(0, 0, w(), h());
            canvas.setColor(theme().accent);
            canvas.fill(0, 0, w(), 2);
            canvas.fill(0, h() - 2, w(), 2);
            canvas.fill(0, 0, 2, h());
            canvas.fill(w() - 2, 0, 2, h());
            canvas.setColor(theme().text);
            drawElidedText(canvas, text_, Weight::SemiBold, 15, Align::kCenter, 20, 0, w() - 40, h());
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
            paintPopupBox(canvas);
            float y = 14;
            for (const std::string& line : lines_) {
                canvas.setColor(&line == &lines_.front() ? theme().text : theme().popupLabel);
                drawElidedText(canvas, line, &line == &lines_.front() ? Weight::Medium : Weight::Regular, 13, Align::kCenter, 10, y, w() - 20, 20);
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
            , tooltip_(context_)
            , dropTarget_(context_)
        {
            context_.overlay = &overlay_;
            context_.chooseFile = [this](FileKind kind) { chooseFile(kind); };
            context_.createInstrument = [this] { createInstrument(); };
            context_.chooseUserFolder = [this] { chooseUserFolder(); };
            context_.showPage = [this](Page page) { showPage(page); };
            context_.showBrowser = [this] { title_.openBrowser(); };
            context_.library = &library_;
            // In a plugin, the letters are for the host
            if (devices) {
                computerKeyboard_ = std::make_unique<ComputerKeyboard>([this](int key, float velocity) { context_.host.note(key, velocity); });
                context_.computerKeyboard = computerKeyboard_.get();
                setAcceptsKeystrokes(true);
            }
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
            addChild(tooltip_, false);
            addChild(dropTarget_, false);
            updatePalette();
            setPalette(&palette_);
            refresh();
            startTimer(30);
        }

        std::function<bool(int)> onZoom; // false if the host refuses the size
        std::function<void()> onTimer;
        std::function<void*()> nativeWindow;
        std::function<char(char)> usLetter;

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
        std::string dragDropFileExtensionRegex() override
        {
            return context_.host.hasFile(FileKind::Kbm) ? R"(\.([sS][fF][zZ]|[sS][cC][lL]|[kK][bB][mM])$)" : R"(\.([sS][fF][zZ]|[sS][cC][lL])$)";
        }
        void dragFilesEnter(const std::vector<std::string>& paths) override
        {
            const std::vector<Dropped> files = usedFiles(paths);
            static constexpr const char* names[kNumFiles] = { "", "the scale ", "the key mapping " };
            std::string text = "Drop to load";
            for (size_t i = 0; i < files.size(); ++i)
                text += (i == 0 ? " " : " and ") + (names[enumIndex(files[i].kind)] + stemOf(files[i].path));
            dropTarget_.show(text);
        }
        void dragFilesExit() override { dropTarget_.setVisible(false); }
        void dropFiles(const std::vector<std::string>& paths) override
        {
            dropTarget_.setVisible(false);
            for (const Dropped& file : usedFiles(paths))
                context_.host.setFile(file.kind, file.path);
        }

        bool keyPress(const visage::KeyEvent& event) override
        {
            // Not those that a popup or a field leaves
            const bool shortcut = event.isCtrlDown() || event.isAltDown() || event.isCmdDown() || event.isMetaDown();
            return computerKeyboard_ && hasKeyboardFocus() && !shortcut && computerKeyboard_->press(letterOf(event), event.isRepeat());
        }
        bool keyRelease(const visage::KeyEvent& event) override
        {
            return computerKeyboard_ && computerKeyboard_->release(letterOf(event));
        }
        void focusChanged(bool focused, bool) override
        {
            if (computerKeyboard_ && !focused)
                computerKeyboard_->releaseAll(); // another one gets the releases
        }

    private:
        static bool hasFocusInside(const visage::Frame& frame)
        {
            const std::vector<visage::Frame*>& children = frame.children();
            return frame.hasKeyboardFocus()
                || std::any_of(children.begin(), children.end(), [](const visage::Frame* child) { return hasFocusInside(*child); });
        }

        /// On a US keyboard, or 0
        char letterOf(const visage::KeyEvent& event) const
        {
            const int code = static_cast<int>(event.keyCode()); // ASCII for the characters
            if (code <= 0 || code >= 128)
                return 0;
            return usLetter ? usLetter(static_cast<char>(code)) : static_cast<char>(code);
        }

        struct Dropped {
            FileKind kind;
            std::string path;
        };
        /// The last one of each kind
        std::vector<Dropped> usedFiles(const std::vector<std::string>& paths) const
        {
            static constexpr const char* extensions[kNumFiles] = { ".sfz", ".scl", ".kbm" };
            std::vector<Dropped> files;
            for (FileKind kind : kAllFiles) {
                const auto isKind = [kind](const std::string& path) { return hasExtension(path, extensions[enumIndex(kind)]); };
                const auto it = std::find_if(paths.rbegin(), paths.rend(), isKind);
                if (it != paths.rend() && context_.host.hasFile(kind))
                    files.push_back({ kind, *it });
            }
            return files;
        }

        static Context& prepare(Context& context)
        {
            context.preferences.load();
            if (context.state.zoom == 0)
                context.state.zoom = context.preferences.zoom;
            context.zoom = static_cast<float>(context.state.zoom) / 100.0f;
            context.theme = Theme::load(context.preferences.theme);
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
            updateStatus();
            overlay_.refresh();
            for (Widget* widget : std::initializer_list<Widget*> { &title_, &output_, shownPage(), &strip_, &keyboard_ })
                widget->refresh();
            if (strip_.preferredHeight() != stripHeight_)
                layout();
            updateTooltip();
            // When a popup or a field closes
            if (computerKeyboard_ && !overlay_.isVisible() && !hasFocusInside(*this))
                requestKeyboardFocus();
        }

        /// Keep the previous status while an instrument loads
        void updateStatus()
        {
            EditorHost& host = context_.host;
            const long long now = visage::time::milliseconds();
            if (host.loading()) {
                if (loadingSince_ == 0)
                    loadingSince_ = now;
                context_.loading = now - loadingSince_ >= kLoadingDelay;
                return;
            }
            loadingSince_ = 0;
            context_.loading = false;
            context_.status = host.file(FileKind::Sfz).empty() ? InstrumentStatus::None
                : host.fileFailed(FileKind::Sfz)               ? InstrumentStatus::Failed
                                                               : InstrumentStatus::Loaded;
        }

        void updateTooltip()
        {
            Widget* widget = context_.hovered;
            // It can disappear without the mouse moving
            const auto shown = [](const visage::Frame* frame) {
                while (frame && frame->isVisible())
                    frame = frame->parent();
                return !frame;
            };
            const bool ready = widget && shown(widget) && visage::time::milliseconds() - context_.hoveredSince > kTooltipDelay;
            const std::string text = ready ? widget->tooltip() : "";
            if (text.empty()) {
                tooltip_.setVisible(false);
                return;
            }
            const visage::Bounds area = widget->tooltipArea();
            const Point origin = widget->origin();
            tooltip_.show(text, { origin.x + area.x(), origin.y + area.y(), area.width(), area.height() },
                width() / context_.zoom, height() / context_.zoom);
        }

        Widget* shownPage()
        {
            switch (context_.state.page) {
            case Page::Settings:
                return &settings_;
            case Page::Devices:
                if (devices_)
                    return devices_.get();
                break;
            case Page::Controls:
                break;
            }
            return &controls_;
        }

        void layout()
        {
            context_.zoom = static_cast<float>(context_.state.zoom) / 100.0f;
            const float w = width() / context_.zoom;
            const float h = height() / context_.zoom;
            const float strip = stripHeight_ = strip_.preferredHeight();
            const float top = kTitleHeight + kOutputHeight;
            strip_.setVisible(strip > 0.0f);
            title_.place(0, 0, w, kTitleHeight);
            output_.place(0, kTitleHeight, w, kOutputHeight);
            controls_.place(0, top, w, h - top - strip - kKeyboardHeight);
            settings_.place(0, top, w, h - top - strip - kKeyboardHeight);
            if (devices_)
                devices_->place(0, top, w, h - top - strip - kKeyboardHeight);
            strip_.place(0, h - kKeyboardHeight - strip, w, strip);
            keyboard_.place(0, h - kKeyboardHeight, w, kKeyboardHeight);
            overlay_.place(0, 0, w, h - kKeyboardHeight); // the keys still play
            dropTarget_.place(0, 0, w, h);
        }

        void updatePalette()
        {
            using visage::TextEditor;
            const Theme& theme = context_.theme;
            palette_.setColor(TextEditor::TextEditorBackground, visage::Color(theme.background));
            palette_.setColor(TextEditor::TextEditorBorder, visage::Color(theme.accent));
            palette_.setColor(TextEditor::TextEditorText, visage::Color(theme.text));
            palette_.setColor(TextEditor::TextEditorDefaultText, visage::Color(theme.secondaryText));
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
            if (page == Page::Settings)
                context_.preferences.load(); // another plugin can have changed them
            refresh(); // the room of the key switches depends on the page
            redrawAll();
        }

        void setZoom(int zoom)
        {
            if (!onZoom(zoom)) {
                showMessage({ "The host refuses this size." });
                return;
            }
            setDefaultZoom(zoom);
            context_.preferences.zoom = zoom;
            // Even if the host keeps the same size
            layout();
            redrawAll();
        }

        void setTheme(const std::string& name)
        {
            Theme::setCurrentName(name);
            context_.preferences.theme = name;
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
            static constexpr const char* titles[kNumFiles] = { "Open an SFZ file", "Open a Scala file", "Open a key mapping" };
            static constexpr const char* extensions[kNumFiles] = { "sfz", "scl", "kbm" };
            const auto index = enumIndex(kind);
            openDialog(FileDialog::Kind::Open, titles[index], context_.host.file(kind), extensions[index],
                [this, kind](const std::string& path) { context_.host.setFile(kind, path); });
        }

        void createInstrument()
        {
            openDialog(FileDialog::Kind::Save, "Create SFZ file", context_.host.file(FileKind::Sfz), "sfz",
                [this](const std::string& chosen) {
                    const std::string path = hasExtension(chosen, ".sfz") ? chosen : chosen + ".sfz";
                    if (!sfizz2::createInstrument(path)) {
                        showMessage({ "This file can't be created:", path });
                        return;
                    }
                    context_.host.setFile(FileKind::Sfz, path);
                    openInEditor(path);
                });
        }

        void chooseUserFolder()
        {
            openDialog(FileDialog::Kind::Folder, "Choose your instrument folder", "", "", [this](const std::string& path) {
                setUserFolder(path);
                context_.preferences.folder = userFolder();
            });
        }

        Context context_;
        InstrumentLibrary library_;
        std::unique_ptr<ComputerKeyboard> computerKeyboard_; // or null
        long long loadingSince_ = 0; // milliseconds, or 0
        float stripHeight_ = 0.0f;
        visage::Palette palette_;
        Overlay overlay_;
        TitleBar title_;
        OutputRow output_;
        ControlsPanel controls_;
        SettingsPanel settings_;
        std::unique_ptr<SettingsPanel> devices_; // or null
        KeyswitchStrip strip_;
        Keyboard keyboard_;
        Tooltip tooltip_;
        DropTarget dropTarget_;
        std::unique_ptr<FileDialog> dialog_;
    };

} // namespace

void Preferences::load()
{
    theme = Theme::currentName();
    folder = userFolder();
    zoom = defaultZoom();
}

struct Editor::Impl {
    Impl(EditorHost& host, EditorState& state, DeviceSettings* devices)
        : state(state)
        , root(host, state, devices)
    {
    }

    float zoom() const { return static_cast<float>(state.zoom) / 100.0f; }

    void setSize(float width, float height)
    {
        window.setMinimumDimensions(kWidth * zoom(), kHeight * zoom());
        window.setWindowDimensions(visage::Dimension::logicalPixels(width), visage::Dimension::logicalPixels(height));
    }

    bool setZoom(int percent)
    {
        const int previousZoom = std::exchange(state.zoom, percent);
        const float previousWidth = window.width();
        const float previousHeight = window.height();
        refused = false;
        setSize(kWidth * zoom(), kHeight * zoom());
        if (!refused)
            return true;
        state.zoom = previousZoom;
        setSize(previousWidth, previousHeight);
        return false;
    }

    EditorState& state;
    visage::ApplicationWindow window;
    Root root;
    bool sizedByHost = false; // some hosts do it, but answer that they don't
    bool refused = false;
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
    impl_->setZoom(state.zoom);
    window.onWindowContentsResized() += [this] {
        impl_->sizedByHost = false;
        impl_->refused = onResizeRequest && !onResizeRequest() && !impl_->sizedByHost;
    };
    impl_->root.onZoom = [this](int zoom) { return impl_->setZoom(zoom); };
    impl_->root.onTimer = [this] {
        if (onTimer)
            onTimer();
    };
    impl_->root.nativeWindow = [this] { return nativeWindow(); };
    impl_->root.usLetter = [this](char letter) { return usLetter ? usLetter(letter) : letter; };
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
    impl_->sizedByHost = true;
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
    width = std::max(width, static_cast<uint32_t>(std::lround(kWidth * impl_->zoom())));
    height = std::max(height, static_cast<uint32_t>(std::lround(kHeight * impl_->zoom())));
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
