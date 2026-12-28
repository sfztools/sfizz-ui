// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz


#pragma once
#include "Desktop.h"
#include <string>

namespace sfizz2 {

/**
 * @brief File dialog of xdg-desktop-portal, for Linux
 *
 * It is the dialog of the desktop, and also works in a Flatpak. The D-Bus
 * library is loaded when needed, so that the plugin doesn't depend on it.
 */
class PortalDialog {
public:
    explicit PortalDialog(const FileDialog::Request& request);
    ~PortalDialog();

    enum class State {
        Open,
        Closed, // `path` is empty if the user cancelled
        Unavailable,
    };
    /// To be called regularly
    State update();
    const std::string& path() const { return path_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string path_;
};

/**
 * @brief Path at which to open a file chosen in the dialog
 *
 * If a Flatpak can't write to the file, the portal gives another path to it, in a
 * folder with nothing else, so without the samples of the instrument. This is the
 * original path if it can be read, or the same path otherwise.
 */
std::string readablePath(const std::string& path);

} // namespace sfizz2
