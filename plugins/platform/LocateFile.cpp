// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "LocateFile.h"
#include "SfizzFileScan.h"

namespace sfizz2 {

/// Where a broken link leads to, or the same path if it is not a link. The name
/// and the folders of the original file help to find it, those of the link don't.
static fs::path targetOfLink(fs::path path)
{
    std::error_code ec;
    // A few links at most, or it would not end if they lead to each other
    for (int depth = 0; depth < 16 && fs::is_symlink(path, ec); ++depth) {
        const fs::path next = fs::read_symlink(path, ec);
        if (ec)
            break;
        path = (path.parent_path() / next).lexically_normal();
    }
    return path;
}

void locateFile(std::string& file)
{
    if (file.empty())
        return;
    try {
        const fs::path path = utf8ToPath(file);
        std::error_code ec;
        fs::path found;
        if (!fs::is_regular_file(path, ec) && SfzFileScan::getInstance().locateRealFile(targetOfLink(path), found))
            file = pathToUtf8(found);
    } catch (const std::exception&) {
        // such as without a home directory
    }
}

} // namespace sfizz2
