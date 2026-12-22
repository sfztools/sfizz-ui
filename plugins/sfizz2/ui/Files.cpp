// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Files.h"
#include "plugin/Filesystem.h"
#include "plugin/SfizzFileScan.h"
#include "plugin/SfizzSettings.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>

namespace sfizz2 {

std::string stemOf(const std::string& path)
{
    return fs::u8path(path).stem().u8string();
}

std::string folderOf(const std::string& path)
{
    return fs::u8path(path).parent_path().u8string();
}

bool hasExtension(const std::string& path, const char* extension)
{
    std::string own = fs::u8path(path).extension().u8string();
    std::transform(own.begin(), own.end(), own.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return own == extension;
}

std::vector<std::string> instrumentsIn(const std::string& folder)
{
    std::vector<std::string> paths;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(folder), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string path = it->path().u8string();
        std::error_code ignored;
        if (hasExtension(path, ".sfz") && it->is_regular_file(ignored))
            paths.push_back(path);
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

bool createInstrument(const std::string& path)
{
    const fs::path file = fs::u8path(path);
    std::error_code ec;
    if (fs::exists(file, ec))
        return true;
    fs::ofstream stream(file);
    stream << "<region> sample=*sine\nampeg_attack=0.02 ampeg_release=0.1\n";
    return stream.good();
}

std::string readFile(const std::string& path)
{
    fs::ifstream stream(fs::u8path(path), std::ios::binary);
    if (!stream)
        return {};
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

std::string joinPath(const std::string& folder, const std::string& path)
{
    return (fs::u8path(folder) / fs::u8path(path)).u8string();
}

std::string userFolder()
{
    try {
        const auto path = SfizzPaths::getSfzConfigDefaultPath();
        return (path ? *path : SfizzPaths::getSfzFallbackDefaultPath()).u8string();
    } catch (const std::exception&) {
        return {}; // such as without a home directory
    }
}

void setUserFolder(const std::string& path)
{
    SfizzPaths::setSfzConfigDefaultPath(fs::u8path(path));
}

int defaultZoom()
{
    return std::clamp(std::atoi(SfizzSettings().load_or("default_zoom", "100").c_str()), 100, 300);
}

void setDefaultZoom(int zoom)
{
    SfizzSettings().store("default_zoom", std::to_string(zoom));
}

} // namespace sfizz2
