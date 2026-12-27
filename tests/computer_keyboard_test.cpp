// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of the notes that the letters of the computer keyboard play

#include "ui/ComputerKeyboard.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                   \
        }                                                               \
    } while (0)

int main()
{
    using Notes = std::vector<std::pair<int, int>>; // keys and velocities
    Notes notes;
    const auto played = [&notes] { return std::exchange(notes, {}); };
    sfizz2::ComputerKeyboard keyboard([&notes](int key, float velocity) {
        notes.push_back({ key, static_cast<int>(std::lround(velocity * 127.0f)) });
    });

    // A chromatic scale, from C4
    int key = 60;
    for (char letter : std::string("awsedftgyhujkolp")) {
        CHECK(keyboard.press(letter, false) && keyboard.release(letter));
        CHECK(played() == Notes({ { key, 100 }, { key, 0 } }));
        ++key;
    }
    for (char letter : std::string("qrim1 ,"))
        CHECK(!keyboard.press(letter, false) && !keyboard.release(letter));
    CHECK(played().empty());

    // A key which is held plays once, and a release without a press does nothing
    CHECK(keyboard.press('a', false) && keyboard.press('a', true) && keyboard.press('a', true));
    CHECK(keyboard.release('a') && keyboard.release('a'));
    CHECK(played() == Notes({ { 60, 100 }, { 60, 0 } }));

    // The note which started stops, even in another octave
    keyboard.press('a', false);
    keyboard.press('x', false);
    keyboard.press('x', true); // once until it is released
    keyboard.release('a');
    keyboard.press('a', false);
    keyboard.press('s', false);
    keyboard.releaseAll();
    keyboard.release('s');
    CHECK(played() == Notes({ { 60, 100 }, { 60, 0 }, { 72, 100 }, { 74, 100 }, { 72, 0 }, { 74, 0 } }));

    // All the notes are in MIDI
    for (int i = 0; i < 20; ++i)
        keyboard.press('x', false);
    keyboard.press('p', false);
    CHECK(keyboard.firstKey() == 108 && played() == Notes({ { 123, 100 } }));
    for (int i = 0; i < 20; ++i)
        keyboard.press('z', false);
    keyboard.release('p');
    CHECK(keyboard.firstKey() == 0 && played() == Notes({ { 123, 0 } }));

    // The lowest velocity still plays
    for (int i = 0; i < 20; ++i)
        keyboard.press('c', false);
    CHECK(keyboard.velocity() == 1);
    keyboard.press('a', false);
    CHECK(played() == Notes({ { 0, 1 } }));
    for (int i = 0; i < 20; ++i)
        keyboard.press('v', false);
    CHECK(keyboard.velocity() == 127);
    return 0;
}
