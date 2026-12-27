// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of what the core tells about the problems of an instrument, for the UI

#include "core/Core.h"
#include "platform/Filesystem.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

using sfizz2::Core;
using sfizz2::FileKind;

struct Host : sfizz2::Host {
    bool scheduleWork(const void*, uint32_t) override { return true; }
    void log(sfizz2::LogLevel level, const char* text) override
    {
        if (level == sfizz2::LogLevel::Error)
            errors.push_back(text);
    }
    void sendMessage(const void*, uint32_t) override { }
    std::vector<std::string> errors;
};

/// Removed at the end
struct Folder {
    fs::path path = fs::temp_directory_path() / ("sfizz-problems-test-" + std::to_string(std::random_device {}()));
    Folder() { fs::create_directories(path); }
    ~Folder()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    std::string write(const char* name, const std::string& text) const
    {
        std::ofstream(path / name, std::ios::binary) << text;
        return pathToUtf8(path / name);
    }
};

size_t countWith(const std::vector<std::string>& texts, const std::string& part)
{
    return static_cast<size_t>(std::count_if(texts.begin(), texts.end(),
        [&part](const std::string& text) { return text.find(part) != std::string::npos; }));
}

bool testProblems()
{
    const Folder folder;
    Host host;
    Core::Options options;
    options.log = true;
    Core core(host, options);
    CHECK(core.description()->numProblems == 0);
    CHECK(core.description()->unsupportedOpcodes.empty());

    const std::string path = folder.write("problems.sfz",
        "<region> sample=*sine foo_bar=1\n"
        "<region> sample=nowhere.wav key=60\n"
        "<region> sample=nowhere.wav key=61 foo_bar=2 other_foo=1\n"
        "#nonsense\n");
    core.setFile(FileKind::Sfz, path);
    auto description = core.description();
    CHECK(description->numRegions == 3); // the ones without a sample keep their number
    CHECK(description->unsupportedOpcodes == (std::vector<std::string> { "foo_bar", "other_foo" }));
    CHECK(description->numProblems == description->problems.size());
    CHECK(countWith(description->problems, "nowhere.wav") == 1); // for both regions
    CHECK(countWith(description->problems, "problems.sfz at line 4") == 1);
    CHECK(countWith(host.errors, "nowhere.wav") == 1); // the host still has them

    // The keys and the key switches which play nothing are not shown
    folder.write("problems.sfz",
        "<region> sample=*sine key=62\n"
        "<region> sample=nowhere.wav key=60 sw_last=24\n");
    core.setFile(FileKind::Sfz, path);
    description = core.description();
    CHECK(description->keyUsed.test(62) && !description->keyUsed.test(60));
    CHECK(!description->keyswitchUsed.test(24));
    CHECK(description->keySpans.empty() && description->playedKeys.empty());

    // Once fixed
    folder.write("problems.sfz", "<region> sample=*sine\n");
    core.setFile(FileKind::Sfz, path);
    description = core.description();
    CHECK(description->numProblems == 0 && description->problems.empty());
    CHECK(description->unsupportedOpcodes.empty());
    return true;
}

// More than the log buffer of the synth can hold
bool testManyProblems()
{
    const Folder folder;
    Host host;
    Core core(host, {});
    std::string text = "<region> sample=*sine\n";
    for (int i = 0; i < 1000; ++i)
        text += "<region> sample=missing" + std::to_string(i) + ".wav\n";
    core.setFile(FileKind::Sfz, folder.write("many.sfz", text));
    const auto description = core.description();
    CHECK(description->numProblems == 1000);
    CHECK(description->problems.size() == sfizz2::LoadLog::kMaxProblems);
    CHECK(countWith(description->problems, "missing0.wav") == 1);
    return true;
}

// Messages which the synth cuts, and a long opcode
bool testLongTexts()
{
    const Folder folder;
    Host host;
    Core core(host, {});
    std::string name;
    for (int i = 0; i < 200; ++i)
        name += "\xc3\xa9"; // two bytes each
    for (const char* prefix : { "", "x" }) {
        const std::string text = "<region> sample=*sine\n<region> sample=" + (prefix + name) + ".wav " + std::string(3000, 'o') + "=1 z_last=1\n";
        core.setFile(FileKind::Sfz, folder.write("long.sfz", text));
        const auto description = core.description();
        CHECK(description->problems.size() == 1);
        const std::string& problem = description->problems[0];
        const size_t first = problem.find('\xc3');
        CHECK(first != std::string::npos && (problem.size() - first) % 2 == 0);
        CHECK(description->unsupportedOpcodes.size() == 2);
        CHECK(description->unsupportedOpcodes[0] == std::string(3000, 'o'));
        CHECK(description->unsupportedOpcodes[1] == "z_last");
    }
    return true;
}

bool testMissingInstrument()
{
    const Folder folder;
    Host host;
    Core core(host, {});
    core.setFile(FileKind::Sfz, pathToUtf8(folder.path / "nothing.sfz"));
    CHECK(core.failedFiles() != 0);
    CHECK(core.description()->numProblems > 0);
    core.setFile(FileKind::Sfz, "");
    CHECK(core.description()->numProblems == 0);
    return true;
}

} // namespace

int main()
{
    const struct {
        const char* name;
        bool (*run)();
    } tests[] = {
        { "problems", testProblems },
        { "many problems", testManyProblems },
        { "long texts", testLongTexts },
        { "missing instrument", testMissingInstrument },
    };
    int failures = 0;
    for (const auto& test : tests) {
        const bool ok = test.run();
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", test.name);
        failures += !ok;
    }
    return failures ? 1 : 0;
}
