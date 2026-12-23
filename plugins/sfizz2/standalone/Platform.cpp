// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Platform.h"
#include "plugin/Filesystem.h"
#include "plugin/NativeHelpers.h"
#include <cstdio>
#include <exception>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace sfizz2 {

#ifdef _WIN32

std::vector<std::string> commandLine(int, char*[])
{
    std::vector<std::string> arguments;
    int count = 0;
    wchar_t** const wide = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; wide && i < count; ++i) {
        const std::unique_ptr<char[]> text(stringToUTF8(wide[i]));
        arguments.push_back(text ? text.get() : "");
    }
    LocalFree(wide);
    return arguments;
}

std::string sessionPath()
{
    const wchar_t* const appData = _wgetenv(L"APPDATA");
    return appData ? (fs::path(appData) / "SFZTools" / "sfizz" / "standalone.session").u8string() : std::string();
}

void showError(const std::string& text)
{
    const std::unique_ptr<wchar_t[]> wide(stringToWideChar(text.c_str()));
    MessageBoxW(nullptr, wide.get(), L"sfizz", MB_OK | MB_ICONERROR);
}

void setUpWindow(void* nativeWindow)
{
    // Visage gives a generic icon to its windows. This is the one of `sfizz.rc`.
    const HINSTANCE module = GetModuleHandleW(nullptr);
    const auto window = static_cast<HWND>(nativeWindow);
    for (WPARAM type : { ICON_BIG, ICON_SMALL }) {
        const int size = GetSystemMetrics(type == ICON_BIG ? SM_CXICON : SM_CXSMICON);
        const HANDLE icon = LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_SHARED);
        SendMessageW(window, WM_SETICON, type, reinterpret_cast<LPARAM>(icon));
    }
}

#else

std::vector<std::string> commandLine(int argc, char* argv[])
{
    return std::vector<std::string>(argv + 1, argv + argc);
}

void showError(const std::string& text)
{
    std::fprintf(stderr, "sfizz: %s\n", text.c_str());
}

#ifndef __APPLE__ // see `Platform.mm`
std::string sessionPath()
{
    try {
        return (getXdgConfigHome() / "SFZTools" / "sfizz" / "standalone.session").u8string();
    } catch (const std::exception&) {
        return {}; // such as without a home directory
    }
}

void setUpWindow(void*)
{
}
#endif

#endif

} // namespace sfizz2
