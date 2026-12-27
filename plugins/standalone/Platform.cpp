// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Platform.h"
#include "../platform/NativeHelpers.h"
#include <cstdio>
#include <exception>
#include <memory>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#elif !defined(__APPLE__)
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <array>
#include <cctype>
#endif

namespace sfizz2 {

std::string sessionPath()
{
    try {
        const fs::path folder = getUserDataDirectory();
        return folder.empty() ? std::string() : pathToUtf8(folder / "standalone.session");
    } catch (const std::exception&) {
        return {}; // such as without a home directory
    }
}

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
void setUpWindow(void*)
{
}

// X11 numbers the keys by their place, but Visage only tells what they type
char usLetter(char typed)
{
    using Letters = std::array<char, 128>;
    static const Letters letters = [] {
        Letters found {};
        Display* const display = XOpenDisplay(nullptr);
        if (!display)
            return found;
        const std::pair<int, const char*> rows[] = { { 24, "qwertyuiop" }, { 38, "asdfghjkl" }, { 52, "zxcvbnm" } };
        for (const auto& [first, names] : rows) {
            for (int i = 0; names[i]; ++i) {
                // As Visage does: the first layout, without Shift
                const KeySym symbol = XkbKeycodeToKeysym(display, static_cast<KeyCode>(first + i), 0, 0);
                if (symbol > 0 && symbol < found.size()) // ASCII
                    found[static_cast<size_t>(std::tolower(static_cast<int>(symbol)))] = names[i];
            }
        }
        XCloseDisplay(display);
        return found;
    }();
    return typed > 0 ? letters[static_cast<size_t>(typed)] : 0;
}
#endif

#endif

} // namespace sfizz2
