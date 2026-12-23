// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz


#pragma once
#include "Desktop.h"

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

} // namespace sfizz2
