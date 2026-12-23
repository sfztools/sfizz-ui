// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Desktop.h"
#include <utility>
#if defined(_WIN32)
#include "plugin/NativeHelpers.h"
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#elif !defined(__APPLE__)
#if defined(SFIZZ2_HAS_PORTAL)
#include "Portal.h"
#endif
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
extern "C" {
extern char** environ;
}
#endif

namespace sfizz2 {

#if defined(_WIN32)

namespace {

    std::wstring wide(const std::string& text)
    {
        std::unique_ptr<wchar_t[]> converted(stringToWideChar(text.c_str()));
        return converted ? converted.get() : L"";
    }

    bool shellExecute(const std::string& file, const wchar_t* verb, const wchar_t* className = nullptr)
    {
        const std::wstring path = wide(file);
        SHELLEXECUTEINFOW info {};
        info.cbSize = sizeof(info);
        info.fMask = className ? SEE_MASK_CLASSNAME : 0;
        info.lpVerb = verb;
        info.lpFile = path.c_str();
        info.lpClass = className;
        info.nShow = SW_SHOW;
        return ShellExecuteExW(&info) != 0;
    }

    std::string runDialog(const FileDialog::Request& request)
    {
        const bool save = request.kind == FileDialog::Kind::Save;
        IFileDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr,
                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
            return {};

        dialog->SetTitle(wide(request.title).c_str());
        DWORD options = 0;
        dialog->GetOptions(&options);
        options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
        if (request.kind == FileDialog::Kind::Folder)
            options |= FOS_PICKFOLDERS;
        dialog->SetOptions(options);

        const std::wstring extension = wide(request.extension);
        const std::wstring pattern = L"*." + extension;
        const COMDLG_FILTERSPEC filters[] = { { pattern.c_str(), pattern.c_str() }, { L"*.*", L"*.*" } };
        if (!extension.empty()) {
            dialog->SetFileTypes(2, filters);
            dialog->SetDefaultExtension(extension.c_str());
        }
        IShellItem* folder = nullptr;
        std::wstring folderPath = wide(request.folder);
        for (wchar_t& c : folderPath)
            c = c == L'/' ? L'\\' : c;
        if (!folderPath.empty() && SUCCEEDED(SHCreateItemFromParsingName(folderPath.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
            dialog->SetFolder(folder);
            folder->Release();
        }

        std::string path;
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(GetAncestor(static_cast<HWND>(request.window), GA_ROOT))) && SUCCEEDED(dialog->GetResult(&item))) {
            wchar_t* text = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &text))) {
                std::unique_ptr<char[]> converted(stringToUTF8(text));
                path = converted ? converted.get() : "";
                CoTaskMemFree(text);
            }
            item->Release();
        }
        dialog->Release();
        return path;
    }

} // namespace

struct FileDialog::Impl {
    Request request;
    bool running = false;
};

FileDialog::FileDialog(const Request& request, std::function<void(const std::string&)> done)
    : impl_(new Impl { request })
    , done_(std::move(done))
{
}

FileDialog::~FileDialog() = default;

bool FileDialog::update()
{
    // The UI is still updated while the dialog is open, and the host can close it
    if (impl_->running)
        return true;
    impl_->running = true;
    const Request request = impl_->request;
    const std::weak_ptr<bool> alive = alive_;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::string path = runDialog(request);
    if (SUCCEEDED(initialized))
        CoUninitialize();
    if (!alive.expired() && !path.empty())
        done_(path);
    return false;
}

void openInEditor(const std::string& path)
{
    shellExecute(path, L"open", L"txtfile");
}

void openFolder(const std::string& path)
{
    shellExecute(path, L"explore");
}

void openUrl(const std::string& url)
{
    shellExecute(url, L"open");
}

#elif !defined(__APPLE__)

namespace {

    /**
     * @brief Run a shell script
     * @param output receives the reading end of a pipe, if not null
     */
    pid_t runShell(const char* script, const std::vector<std::string>& arguments, int* output)
    {
        std::vector<char*> argv { const_cast<char*>("/bin/sh"), const_cast<char*>("-c"),
            const_cast<char*>(script), const_cast<char*>("sfizz") };
        for (const std::string& argument : arguments)
            argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);

        // Link with the libraries of the system, not those from the host's bundle
        std::vector<char*> environment;
        for (char** variable = environ; *variable; ++variable) {
            if (std::strncmp(*variable, "LD_LIBRARY_PATH=", 16) && std::strncmp(*variable, "LD_PRELOAD=", 11))
                environment.push_back(*variable);
        }
        environment.push_back(nullptr);

        int ends[2] = { -1, -1 };
        if (output && pipe2(ends, O_CLOEXEC) != 0)
            return -1;
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        if (output)
            posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
        // In its own group, so as to stop the script with what it started
        posix_spawnattr_t attributes;
        posix_spawnattr_init(&attributes);
        posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attributes, 0);

        pid_t pid = -1;
        const int error = posix_spawn(&pid, argv[0], &actions, &attributes, argv.data(), environment.data());
        posix_spawn_file_actions_destroy(&actions);
        posix_spawnattr_destroy(&attributes);
        if (output) {
            close(ends[1]);
            if (error)
                close(ends[0]);
            else {
                fcntl(ends[0], F_SETFL, O_NONBLOCK);
                *output = ends[0];
            }
        }
        return error ? -1 : pid;
    }

    /// @return the exit code, or -1
    int waitFor(pid_t pid)
    {
        int status = -1;
        pid_t result;
        while ((result = waitpid(pid, &status, 0)) == -1 && errno == EINTR) { }
        return result == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }

    constexpr int kNoDialog = 127; // exit code of the script below

    /// Without waiting for the program which the script starts
    void runDetached(const char* script, const std::string& argument)
    {
        const pid_t pid = runShell(script, { argument }, nullptr);
        if (pid > 0)
            waitFor(pid);
    }

} // namespace

struct FileDialog::Impl {
    Request request;
#if defined(SFIZZ2_HAS_PORTAL)
    std::unique_ptr<PortalDialog> portal;
#endif
    // Script which runs a program, if there is no portal
    pid_t pid = -1;
    int output = -1;
    std::string text;

    ~Impl()
    {
        if (output >= 0)
            close(output);
        if (pid > 0) {
            kill(-pid, SIGKILL); // which can't make the UI wait
            waitFor(pid);
        }
    }

    void runScript();
};

FileDialog::FileDialog(const Request& request, std::function<void(const std::string&)> done)
    : impl_(std::make_unique<Impl>())
    , done_(std::move(done))
{
    impl_->request = request;
#if defined(SFIZZ2_HAS_PORTAL)
    impl_->portal = std::make_unique<PortalDialog>(request);
#else
    impl_->runScript();
#endif
}

void FileDialog::Impl::runScript()
{
    // Arguments: kind, title, folder, extension
    static constexpr const char* script = R"sh(
kind=$1 title=$2 folder=$3 pattern="*.$4 *.$(echo "$4" | tr a-z A-Z)"
[ -n "$4" ] || pattern="*"
if command -v zenity >/dev/null 2>&1; then
    set -- --file-selection --title="$title"
    [ -n "$folder" ] && set -- "$@" --filename="$folder/"
    case $kind in
        folder) set -- "$@" --directory ;;
        save) set -- "$@" --save --confirm-overwrite ;;
    esac
    [ "$kind" != folder ] && set -- "$@" --file-filter="${pattern%% *} | $pattern" --file-filter="* | *"
    exec zenity "$@" 2>/dev/null
elif command -v kdialog >/dev/null 2>&1; then
    [ -n "$folder" ] || folder=$HOME
    pattern="${pattern%% *} ($pattern)|* (*)"
    case $kind in
        folder) exec kdialog --title "$title" --getexistingdirectory "$folder" ;;
        save) exec kdialog --title "$title" --getsavefilename "$folder" "$pattern" ;;
        *) exec kdialog --title "$title" --getopenfilename "$folder" "$pattern" ;;
    esac
fi
exit 127
)sh";
    const char* kind = request.kind == Kind::Folder ? "folder" : request.kind == Kind::Save ? "save"
                                                                                            : "open";
    pid = runShell(script, { kind, request.title, request.folder, request.extension }, &output);
}

FileDialog::~FileDialog() = default;

bool FileDialog::update()
{
    if (!impl_)
        return false;

#if defined(SFIZZ2_HAS_PORTAL)
    if (impl_->portal) {
        const PortalDialog::State state = impl_->portal->update();
        if (state == PortalDialog::State::Open)
            return true;
        if (state == PortalDialog::State::Closed) {
            const std::string path = impl_->portal->path();
            impl_.reset();
            if (!path.empty())
                done_(path);
            return false;
        }
        impl_->portal.reset();
        impl_->runScript();
    }
#endif
    if (impl_->pid <= 0) {
        unavailable_ = true;
        return false;
    }

    char buffer[1024];
    ssize_t count;
    while ((count = read(impl_->output, buffer, sizeof(buffer))) > 0)
        impl_->text.append(buffer, static_cast<size_t>(count));
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return true;

    // The dialog is closed
    const int code = waitFor(impl_->pid); // -1 if the host already has it
    unavailable_ = code == kNoDialog;
    impl_->pid = -1;
    std::string path = code <= 0 ? std::move(impl_->text) : "";
    impl_.reset();
    while (!path.empty() && path.back() == '\n')
        path.pop_back();
    if (!path.empty())
        done_(path);
    return false;
}

void openInEditor(const std::string& path)
{
    // SFZ files are often associated with a player, so look for a text editor
    runDetached(R"sh(
{
    editor=$(xdg-mime query default text/plain)
    [ -n "$editor" ] && gtk-launch "${editor%.desktop}" "$1" || xdg-open "$1"
} >/dev/null 2>&1 &
)sh",
        path);
}

void openFolder(const std::string& path)
{
    runDetached("xdg-open \"$1\" >/dev/null 2>&1 &", path);
}

void openUrl(const std::string& url)
{
    openFolder(url);
}

#endif

} // namespace sfizz2
