// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "InstrumentLibrary.h"
#include "../platform/Filesystem.h"
#include "Files.h"
#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace sfizz2 {

namespace {

    constexpr int kMaxDepth = 12;
    constexpr std::chrono::seconds kLifetime { 20 };

    std::string lowercase(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    struct Finder {
        const std::atomic<bool>& stopped;
        InstrumentList found;
        std::set<fs::path> visited; // because of the links to folders

        void search(const fs::path& folder, int depth)
        {
            std::error_code ec;
            const fs::path real = fs::canonical(folder, ec);
            if (ec || !visited.insert(real).second)
                return;

            InstrumentList files;
            std::vector<std::string> folders;
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                if (stopped)
                    return;
                std::error_code ignored;
                std::string path = pathToUtf8(it->path());
                if (hasExtension(path, ".sfz")) {
                    if (it->is_regular_file(ignored))
                        files.push_back(std::move(path));
                } else if (depth < kMaxDepth && it->is_directory(ignored)) {
                    folders.push_back(std::move(path));
                }
            }
            std::sort(files.begin(), files.end(), comesBefore);
            std::sort(folders.begin(), folders.end(), comesBefore);
            found.insert(found.end(), files.begin(), files.end());
            for (const std::string& path : folders)
                search(utf8ToPath(path), depth + 1);
        }
    };

    /// Without the separator at the end, which would be an empty name
    fs::path folderPath(const std::string& folder)
    {
        const fs::path path = utf8ToPath(folder);
        return path.has_filename() ? path : path.parent_path();
    }

} // namespace

InstrumentList findInstruments(const std::string& root, const std::atomic<bool>& stopped)
{
    Finder finder { stopped, {}, {} };
    finder.search(folderPath(root), 0);
    return std::move(finder.found);
}

InstrumentList instrumentsOf(const InstrumentList& instruments, const std::string& folder)
{
    const fs::path parent = folderPath(folder);
    InstrumentList files;
    std::copy_if(instruments.begin(), instruments.end(), std::back_inserter(files),
        [&parent](const std::string& path) { return utf8ToPath(path).parent_path() == parent; });
    return files;
}

std::vector<std::string> foldersOf(const InstrumentList& instruments, const std::string& folder)
{
    const fs::path parent = folderPath(folder);
    std::vector<std::string> folders;
    for (const std::string& path : instruments) {
        const fs::path file = utf8ToPath(path);
        const auto [inParent, inFile] = std::mismatch(parent.begin(), parent.end(), file.begin(), file.end());
        if (inParent != parent.end() || inFile == file.end() || std::next(inFile) == file.end())
            continue;
        // Those of the same subfolder follow each other
        std::string child = pathToUtf8(parent / *inFile);
        if (folders.empty() || folders.back() != child)
            folders.push_back(std::move(child));
    }
    return folders;
}

InstrumentList searchInstruments(const InstrumentList& instruments, const std::string& root, const std::string& text)
{
    std::istringstream stream(lowercase(text));
    std::vector<std::string> words;
    for (std::string word; stream >> word;)
        words.push_back(word);
    const auto matches = [&words](const std::string& name) {
        return std::all_of(words.begin(), words.end(), [&name](const std::string& word) { return name.find(word) != std::string::npos; });
    };
    InstrumentList found, foundWithFolders;
    for (const std::string& path : instruments) {
        const std::string name = lowercase(stemOf(path));
        if (matches(name)) {
            found.push_back(path);
            continue;
        }
        const std::string folder = folderOf(path);
        const bool inRoot = folder.compare(0, root.size(), root) == 0;
        if (inRoot && matches(lowercase(folder.substr(root.size())) + "/" + name))
            foundWithFolders.push_back(path);
    }
    found.insert(found.end(), foundWithFolders.begin(), foundWithFolders.end());
    return found;
}

std::vector<std::string> folderNamesBelow(const std::string& root, const std::string& folder)
{
    std::vector<std::string> names;
    if (!isInFolder(folder, root))
        return names;
    const fs::path parent = folderPath(root);
    const fs::path child = folderPath(folder);
    for (auto it = std::next(child.begin(), std::distance(parent.begin(), parent.end())); it != child.end(); ++it)
        names.push_back(pathToUtf8(*it));
    return names;
}

bool isInFolder(const std::string& path, const std::string& folder)
{
    const fs::path parent = folderPath(folder);
    const fs::path child = utf8ToPath(path);
    return !parent.empty() && std::mismatch(parent.begin(), parent.end(), child.begin(), child.end()).first == parent.end();
}

void InstrumentLibrary::update(const std::string& folder)
{
    const std::string root = pathToUtf8(folderPath(folder));
    const bool recent = updatedAt_ && std::chrono::steady_clock::now() - *updatedAt_ < kLifetime;
    if (root == root_ && (thread_.joinable() || recent))
        return;
    stop();
    if (root != root_) {
        root_ = root;
        instruments_.clear();
        searching_ = !root.empty();
    }
    if (root.empty())
        return;
    stopped_ = false;
    finished_ = false;
    thread_ = std::thread([this, root] {
        found_ = findInstruments(root, stopped_);
        finished_ = true;
    });
}

bool InstrumentLibrary::refresh()
{
    if (!thread_.joinable() || !finished_)
        return false;
    thread_.join();
    updatedAt_ = std::chrono::steady_clock::now();
    const bool changed = searching_ || instruments_ != found_;
    searching_ = false;
    instruments_ = std::move(found_);
    found_.clear();
    return changed;
}

void InstrumentLibrary::stop()
{
    stopped_ = true;
    if (thread_.joinable())
        thread_.join();
}

} // namespace sfizz2
