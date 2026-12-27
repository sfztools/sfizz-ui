// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <string>
#include <vector>

// Paths are in UTF-8

namespace sfizz2 {

/// Name without the folder and the extension
std::string stemOf(const std::string& path);
std::string folderOf(const std::string& path);
/// Name of a folder, without those which contain it
std::string folderName(const std::string& folder);
bool fileExists(const std::string& path);
/// Whether the extension is this one, in lower case and with its dot
bool hasExtension(const std::string& path, const char* extension);

/// Whether they are written the same, but for the separators: Windows has two
bool samePath(const std::string& a, const std::string& b);
/// Order of the lists of files: without regard to the case, unless it is the only difference
bool comesBefore(const std::string& a, const std::string& b);

/// Paths of the SFZ files of a folder, sorted
std::vector<std::string> instrumentsIn(const std::string& folder);
/// Create a simple instrument if there is no file there
bool createInstrument(const std::string& path);
/// Contents of a file, empty if it can't be read
std::string readFile(const std::string& path);
/// Path relative to a folder which may end with a separator or not
std::string joinPath(const std::string& folder, const std::string& path);

/// SFZ folder of the user
std::string userFolder();
void setUserFolder(const std::string& path);

/// Zoom of a new window, in percent
int defaultZoom();
void setDefaultZoom(int zoom);

} // namespace sfizz2
