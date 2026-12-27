// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Paths are in UTF-8

namespace sfizz2 {

/// SFZ files, in the order of the browser: those of a folder come before those of
/// its subfolders
using InstrumentList = std::vector<std::string>;

/// All the SFZ files of a folder and of its subfolders
/// @param stopped to give up, with what was found until then
InstrumentList findInstruments(const std::string& root, const std::atomic<bool>& stopped);
/// The files directly in a folder
InstrumentList instrumentsOf(const InstrumentList& instruments, const std::string& folder);
/// The subfolders of a folder which have some, directly or not
std::vector<std::string> foldersOf(const InstrumentList& instruments, const std::string& folder);
/// Those which have all the words of the text in their name, then those which need the
/// names of their folders for it
/// @param root whose own path doesn't count
InstrumentList searchInstruments(const InstrumentList& instruments, const std::string& root, const std::string& text);
/// Names of the folders from the root, without it, to this one. Empty if it is not in the root.
std::vector<std::string> folderNamesBelow(const std::string& root, const std::string& folder);
/// Whether a path is in this folder or in one of its subfolders
bool isInFolder(const std::string& path, const std::string& folder);

/**
 * @brief The instruments of the user, which a thread looks for
 *
 * All the functions are for the thread of the UI.
 */
class InstrumentLibrary {
public:
    ~InstrumentLibrary() { stop(); }

    /// Look for the instruments, if it is another folder or if the last time is old
    void update(const std::string& folder);
    /// Get the result when there is a new one
    /// @return whether there is
    bool refresh();

    /// Without a separator at its end
    const std::string& root() const { return root_; }
    const InstrumentList& instruments() const { return instruments_; }
    /// Whether nothing is known of this folder yet
    bool searching() const { return searching_; }

private:
    void stop();

    std::string root_;
    InstrumentList instruments_;
    bool searching_ = false;
    std::optional<std::chrono::steady_clock::time_point> updatedAt_; // or not yet

    std::thread thread_;
    std::atomic<bool> stopped_ { false };
    std::atomic<bool> finished_ { false };
    InstrumentList found_; // by the thread, until it is finished
};

} // namespace sfizz2
