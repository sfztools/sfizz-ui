// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Theme.h"
#include "plugin/Filesystem.h"
#include "plugin/NativeHelpers.h"
#include "plugin/SfizzSettings.h"
#include <pugixml.hpp>
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace sfizz2 {

namespace {

    constexpr const char* kDefaultName = "Default";
    constexpr const char* kSettingsKey = "current_theme"; // as in sfizz 1

    fs::path themesFolderPath()
    {
#if defined(_WIN32)
        const wchar_t* appData = _wgetenv(L"APPDATA");
        return appData ? fs::path(appData) / "SFZTools" / "sfizz" / "Themes" : fs::path();
#elif defined(__APPLE__)
        const char* home = std::getenv("HOME");
        return home ? fs::path(home) / "Library" / "Application Support" / "SFZTools" / "sfizz" / "Themes" : fs::path();
#else
        return getXdgConfigHome() / "SFZTools" / "sfizz" / "themes";
#endif
    }

    /// Folder with the themes of the user, or empty
    fs::path themesFolder()
    {
        const fs::path path = themesFolderPath();
        return path.is_absolute() ? path : fs::path();
    }

    bool readColor(const char* text, uint32_t& color)
    {
        if (text[0] != '#' || std::strspn(text + 1, "0123456789abcdefABCDEF") != 6 || text[7] != '\0')
            return false;
        color = 0xff000000 | static_cast<uint32_t>(std::strtoul(text + 1, nullptr, 16));
        return true;
    }

} // namespace

Theme Theme::load(const std::string& name)
{
    Theme theme;
    const fs::path folder = themesFolder();
    if (name == kDefaultName || folder.empty())
        return theme;

    pugi::xml_document document;
    const fs::path path = folder / fs::u8path(name + ".xml");
    if (!document.load_file(path.c_str()))
        return theme;
    for (pugi::xml_node node : document.child("sfizz-theme").children("color")) {
        const char* color = node.attribute("name").as_string();
#define SFIZZ2_COLOR(name, value)   \
    if (!std::strcmp(color, #name)) \
        readColor(node.text().as_string(), theme.name);
        SFIZZ2_THEME_COLORS(SFIZZ2_COLOR)
#undef SFIZZ2_COLOR
    }
    return theme;
}

std::vector<std::string> Theme::names()
{
    std::vector<std::string> names { kDefaultName };
    std::error_code ec;
    for (fs::directory_iterator it(themesFolder(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == ".xml" && it->path().stem() != kDefaultName)
            names.push_back(it->path().stem().u8string());
    }
    std::sort(names.begin() + 1, names.end());
    return names;
}

std::string Theme::currentName()
{
    const std::string name = SfizzSettings().load_or(kSettingsKey, kDefaultName);
    const auto all = names();
    return std::find(all.begin(), all.end(), name) != all.end() ? name : kDefaultName;
}

void Theme::setCurrentName(const std::string& name)
{
    SfizzSettings().store(kSettingsKey, name);
}

} // namespace sfizz2
