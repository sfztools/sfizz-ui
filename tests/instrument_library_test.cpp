// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of what the browser of the UI shows

#include "platform/Filesystem.h"
#include "ui/Files.h"
#include "ui/InstrumentLibrary.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

using namespace sfizz2;
using Names = std::vector<std::string>;

/// Removed at the end
struct Folder {
    const fs::path path = fs::temp_directory_path() / ("sfizz-library-test-" + std::to_string(std::random_device()()));

    ~Folder()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    void add(const std::string& file) const
    {
        const fs::path full = path / utf8ToPath(file);
        fs::create_directories(full.parent_path());
        fs::ofstream(full) << "<region> sample=*sine\n";
    }
    std::string name() const { return pathToUtf8(path); }
    /// Relative to this one, with slashes
    Names relative(const Names& paths) const
    {
        Names names;
        for (const std::string& full : paths) {
            names.push_back(pathToUtf8(utf8ToPath(full).lexically_relative(path)));
            std::replace(names.back().begin(), names.back().end(), '\\', '/');
        }
        return names;
    }
};

bool testFolders()
{
    Folder folder;
    for (const char* file : { "b.sfz", "A.SFZ", "notes.txt", "Strings/Cello.sfz", "Strings/Solo/violin.sfz", "Strings/Solo/Viola.sfz",
             "brass/Horn.sfz", "Samples/a.wav", "Strings 2/Cello.sfz" })
        folder.add(file);
    const std::atomic<bool> stopped { false };
    const InstrumentList all = findInstruments(folder.name(), stopped);
    CHECK(folder.relative(all) == Names({ "A.SFZ", "b.sfz", "brass/Horn.sfz", "Strings/Cello.sfz", "Strings/Solo/Viola.sfz", "Strings/Solo/violin.sfz", "Strings 2/Cello.sfz" }));
    CHECK(findInstruments(folder.name() + "/", stopped) == all);

    const std::string strings = joinPath(folder.name(), "Strings");
    CHECK(folder.relative(instrumentsOf(all, folder.name())) == Names({ "A.SFZ", "b.sfz" }));
    CHECK(folder.relative(instrumentsOf(all, strings)) == Names({ "Strings/Cello.sfz" }));
    // Without those which have no instrument
    CHECK(folder.relative(foldersOf(all, folder.name())) == Names({ "brass", "Strings", "Strings 2" }));
    CHECK(folder.relative(foldersOf(all, strings)) == Names({ "Strings/Solo" }));
    CHECK(foldersOf(all, joinPath(strings, "Solo")).empty());

    const auto search = [&](const char* text) { return folder.relative(searchInstruments(all, folder.name(), text)); };
    CHECK(search("  CELL o") == Names({ "Strings/Cello.sfz", "Strings 2/Cello.sfz" }));
    CHECK(search(" ") == folder.relative(all));
    // With the names of the folders, but not of those which contain the library
    CHECK(search("solo VIOL") == Names({ "Strings/Solo/Viola.sfz", "Strings/Solo/violin.sfz" }));
    CHECK(search("horn brass") == Names({ "brass/Horn.sfz" }));
    CHECK(search("sfizz-library-test").empty() && search("sfz").empty() && search("solo horn").empty());
    // The names of the files come first
    CHECK(search("b") == Names({ "b.sfz", "brass/Horn.sfz" }));

    CHECK(folderNamesBelow(folder.name(), joinPath(strings, "Solo")) == Names({ "Strings", "Solo" }));
    CHECK(folderNamesBelow(folder.name() + "/", strings + "/") == Names({ "Strings" }));
    CHECK(folderNamesBelow(folder.name(), folder.name()).empty() && folderNamesBelow(strings, folder.name()).empty());

    CHECK(isInFolder(strings, folder.name()) && isInFolder(folder.name(), folder.name() + "/"));
    CHECK(!isInFolder(joinPath(folder.name(), "Strings 2"), strings) && !isInFolder(folder.name(), strings));
    CHECK(!isInFolder(strings, ""));
    CHECK(samePath(folder.name() + "//Strings", strings) && !samePath(folder.name(), strings));
#ifdef _WIN32
    CHECK(samePath("C:/SFZ/Piano", "C:\\SFZ\\Piano"));
#endif
    // The same order out of the library
    CHECK(folder.relative(instrumentsIn(folder.name())) == Names({ "A.SFZ", "b.sfz" }));
    CHECK(comesBefore("a", "B") && comesBefore("B", "c") && comesBefore("A", "a") && !comesBefore("a", "A"));
    CHECK(comesBefore("a", "AB") && !comesBefore("AB", "a") && !comesBefore("a", "a"));
    CHECK(folderName(strings) == "Strings" && folderName(strings + "/") == "Strings" && folderName("") == "");

    const std::atomic<bool> alreadyStopped { true };
    CHECK(findInstruments(folder.name(), alreadyStopped).empty());
    CHECK(findInstruments(joinPath(folder.name(), "missing"), stopped).empty());
    CHECK(findInstruments("", stopped).empty());
    return true;
}

bool testLinks()
{
    Folder folder;
    folder.add("Piano/Grand.sfz");
    std::error_code ec;
    fs::create_directory_symlink(folder.path, folder.path / "Piano" / "loop", ec);
    if (ec)
        return true; // Windows only allows it to some users
    const std::atomic<bool> stopped { false };
    CHECK(folder.relative(findInstruments(folder.name(), stopped)) == Names({ "Piano/Grand.sfz" }));
    return true;
}

bool waitFor(InstrumentLibrary& library)
{
    for (int i = 0; i < 1000; ++i) {
        if (library.refresh())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

bool testLibrary()
{
    Folder folder, other;
    folder.add("Harp.sfz");
    InstrumentLibrary library;
    CHECK(!library.refresh() && library.instruments().empty());

    library.update(folder.name() + "/");
    CHECK(library.searching() && library.root() == folder.name());
    CHECK(waitFor(library));
    CHECK(!library.searching() && folder.relative(library.instruments()) == Names({ "Harp.sfz" }));

    // A folder without any, while the user goes from one to the other
    library.update(other.name());
    library.update(folder.name());
    library.update(other.name());
    CHECK(library.searching() && library.instruments().empty());
    CHECK(waitFor(library));
    CHECK(!library.searching() && library.instruments().empty());

    // No folder
    library.update("");
    CHECK(!library.searching() && library.root().empty() && !library.refresh());

    library.update(folder.name()); // it is stopped at the end
    return true;
}

} // namespace

int main()
{
    return testFolders() && testLinks() && testLibrary() ? 0 : 1;
}
