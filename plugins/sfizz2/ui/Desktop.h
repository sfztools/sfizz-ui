// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <functional>
#include <memory>
#include <string>

namespace sfizz2 {

/**
 * @brief A dialog of the system to choose a file
 *
 * It does not block the UI, except on Windows. It is closed or forgotten with
 * this object.
 */
class FileDialog {
public:
    enum class Kind {
        Open,
        Save,
        Folder,
    };
    struct Request {
        Kind kind = Kind::Open;
        std::string title;
        std::string folder; // where it begins, or empty
        std::string extension; // such as "sfz"
        void* window = nullptr; // native handle of the plugin window
    };

    /// @param done called with the path, unless the user cancels
    FileDialog(const Request& request, std::function<void(const std::string&)> done);
    ~FileDialog();

    /// To be called regularly. Calls the function given to the constructor.
    /// @return false when the dialog is closed
    bool update();
    /// Once closed: whether the system has no such dialog
    bool unavailable() const { return unavailable_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::function<void(const std::string&)> done_;
    bool unavailable_ = false;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

/// Open a text file in the editor of the user
void openInEditor(const std::string& path);
void openFolder(const std::string& path);
void openUrl(const std::string& url);

} // namespace sfizz2
