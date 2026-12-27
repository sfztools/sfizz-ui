// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Files.h"
#include "../platform/Filesystem.h"
#include "../platform/SfizzFileScan.h"
#include "../platform/SfizzSettings.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>

namespace sfizz2 {

std::string stemOf(const std::string& path)
{
    return pathToUtf8(utf8ToPath(path).stem());
}

std::string folderOf(const std::string& path)
{
    return pathToUtf8(utf8ToPath(path).parent_path());
}

std::string folderName(const std::string& folder)
{
    const size_t end = folder.find_last_not_of("/\\");
    if (end == std::string::npos)
        return folder;
    const size_t separator = folder.find_last_of("/\\", end);
    const size_t start = separator == std::string::npos ? 0 : separator + 1;
    return folder.substr(start, end + 1 - start);
}

bool fileExists(const std::string& path)
{
    std::error_code ec;
    return fs::exists(utf8ToPath(path), ec);
}

bool hasExtension(const std::string& path, const char* extension)
{
    std::string own = pathToUtf8(utf8ToPath(path).extension());
    std::transform(own.begin(), own.end(), own.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return own == extension;
}

bool samePath(const std::string& a, const std::string& b)
{
    return utf8ToPath(a) == utf8ToPath(b);
}

bool comesBefore(const std::string& a, const std::string& b)
{
    const auto lower = [](char c) { return std::tolower(static_cast<unsigned char>(c)); };
    const auto [inA, inB] = std::mismatch(a.begin(), a.end(), b.begin(), b.end(), [&lower](char x, char y) { return lower(x) == lower(y); });
    if (inA == a.end() && inB == b.end())
        return a < b;
    return inB != b.end() && (inA == a.end() || lower(*inA) < lower(*inB));
}

std::vector<std::string> instrumentsIn(const std::string& folder)
{
    std::vector<std::string> paths;
    std::error_code ec;
    for (fs::directory_iterator it(utf8ToPath(folder), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string path = pathToUtf8(it->path());
        std::error_code ignored;
        if (hasExtension(path, ".sfz") && it->is_regular_file(ignored))
            paths.push_back(path);
    }
    std::sort(paths.begin(), paths.end(), comesBefore);
    return paths;
}

bool createInstrument(const std::string& path)
{
    const fs::path file = utf8ToPath(path);
    std::error_code ec;
    if (fs::exists(file, ec))
        return true;
    fs::ofstream stream(file);
    stream << "<region> sample=*sine\nampeg_attack=0.02 ampeg_release=0.1\n";
    return stream.good();
}

std::string readFile(const std::string& path)
{
    fs::ifstream stream(utf8ToPath(path), std::ios::binary);
    if (!stream)
        return {};
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

std::string joinPath(const std::string& folder, const std::string& path)
{
    return pathToUtf8(utf8ToPath(folder) / utf8ToPath(path));
}

std::string userFolder()
{
    try {
        const auto path = SfizzPaths::getSfzConfigDefaultPath();
        return pathToUtf8(path ? *path : SfizzPaths::getSfzFallbackDefaultPath());
    } catch (const std::exception&) {
        return {}; // such as without a home directory
    }
}

void setUserFolder(const std::string& path)
{
    SfizzPaths::setSfzConfigDefaultPath(utf8ToPath(path));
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
