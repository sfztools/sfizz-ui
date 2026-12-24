// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace fs {
using namespace std::filesystem;
using ifstream = std::ifstream;
using ofstream = std::ofstream;
using fstream = std::fstream;
} // namespace fs

// The strings are in UTF-8, which std::filesystem has as another type
inline fs::path utf8ToPath(std::string_view text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}
inline std::string pathToUtf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}
