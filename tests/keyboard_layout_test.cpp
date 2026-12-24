// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests of the position of the keys on the screen

#include "ui/KeyboardLayout.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

#define CHECK(condition)                                                                             \
    do {                                                                                             \
        if (!(condition)) {                                                                          \
            std::printf("%s:%d: %s, for %d to %d, width %g, scale %g, key %d\n", __FILE__, __LINE__, \
                #condition, firstKey, endKey, width, scale, key);                                    \
            return false;                                                                            \
        }                                                                                            \
    } while (0)

namespace {

using sfizz2::KeyboardLayout;

bool testLayout(int firstKey, int endKey, float width, float scale)
{
    const KeyboardLayout keys(firstKey, endKey, width, scale);
    int key = firstKey;
    const auto isPixel = [scale](float position) { return std::abs(position * scale - std::round(position * scale)) < 0.01f; };
    const auto pixels = [scale](float length) { return static_cast<int>(std::lround(length * scale)); };
    const int gap = pixels(keys.gap());
    const int whiteWidth = pixels(keys.width(firstKey));
    const int blackWidth = pixels(keys.width(firstKey + 1));
    int narrowest = whiteWidth;
    int widest = whiteWidth;
    int end = -gap; // of the previous white key

    CHECK(gap >= 1);
    CHECK(blackWidth > gap && blackWidth < whiteWidth);
    for (; key < endKey; ++key) {
        const float left = keys.left(key);
        CHECK(isPixel(left));
        CHECK(isPixel(left + keys.width(key)));
        if (KeyboardLayout::isBlack(key)) {
            CHECK(pixels(keys.width(key)) == blackWidth);
            // As much on both of the white keys
            CHECK(end - pixels(left) == pixels(left + keys.width(key)) - (end + gap));
        } else {
            CHECK(pixels(left) == end + gap);
            end = pixels(left + keys.width(key));
            narrowest = std::min(narrowest, pixels(keys.width(key)));
            widest = std::max(widest, pixels(keys.width(key)));
        }
        // The slots follow each other, and are over their key
        CHECK(keys.slotLeft(key) >= left);
        CHECK(keys.slotLeft(key) < keys.slotLeft(key + 1));
        // The mouse finds the key which is drawn there
        const float middle = (keys.slotLeft(key) + keys.slotLeft(key + 1) - keys.gap()) * 0.5f;
        CHECK(keys.keyAt(middle, true) == key);
        CHECK(!KeyboardLayout::isBlack(keys.keyAt(middle, false)));
    }
    key = -1; // what follows is about the whole keyboard
    CHECK(widest - narrowest <= 1);
    CHECK(end == pixels(width));
    CHECK(pixels(keys.slotLeft(endKey)) == end + gap);
    CHECK(keys.keyAt(-1.0f, true) == -1);
    CHECK(keys.keyAt(width + 2.0f * keys.gap(), true) == -1);
    return true;
}

} // namespace

int main()
{
    bool success = true;
    for (const int firstKey : { 0, 12 }) {
        for (const int endKey : { 120, 128 }) {
            for (const float scale : { 1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f }) {
                // In pixels, as the window can be resized
                for (int width = static_cast<int>(775 * scale); width < 1000 * scale; ++width)
                    success = testLayout(firstKey, endKey, static_cast<float>(width) / scale, scale) && success;
            }
        }
    }
    std::printf("[%s] keyboard layout\n", success ? "PASS" : "FAIL");
    return success ? 0 : 1;
}
