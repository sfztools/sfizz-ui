// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <algorithm>
#include <cmath>

namespace sfizz2 {

/**
 * @brief Horizontal position of the keys of the keyboard
 *
 * All the edges are on pixels of the screen, otherwise they would be rounded one
 * by one when drawn. The gaps and the black keys thus always have the same width,
 * and those of the white keys differ by one pixel at most.
 */
class KeyboardLayout {
public:
    /// The scale is the number of pixels for each unit of the width and positions.
    /// The first and last keys are white.
    KeyboardLayout(int firstKey, int endKey, float width, float scale)
        : firstKey_(firstKey)
        , endKey_(endKey)
        , scale_(scale)
        , gap_(std::max(1.0f, std::round(scale)))
        , pitch_((std::round(width * scale) + gap_) / static_cast<float>(whiteKeysBelow(endKey) - whiteKeysBelow(firstKey)))
        // Centered on a gap, so with as many pixels on both sides
        , blackWidth_(gap_ + 2.0f * std::round((kBlackKeyWidth * pitch_ - gap_) * 0.5f))
    {
    }

    static constexpr bool isBlack(int key)
    {
        const int note = key % 12;
        return note == 1 || note == 3 || note == 6 || note == 8 || note == 10;
    }

    float gap() const { return gap_ / scale_; }
    float left(int key) const { return leftPixel(key) / scale_; }
    float width(int key) const
    {
        return (isBlack(key) ? blackWidth_ : whiteEdge(whiteKeysBelow(key) + 1) - gap_ - leftPixel(key)) / scale_;
    }

    /// Where a key starts at the top of the keyboard, between the black ones. It can
    /// be the one after the last.
    float slotLeft(int key) const
    {
        if (key >= endKey_)
            return whiteEdge(whiteKeysBelow(endKey_)) / scale_;
        const bool afterBlack = key > firstKey_ && !isBlack(key) && isBlack(key - 1);
        return afterBlack ? left(key - 1) + width(key - 1) : left(key);
    }

    /// Key at this position, or -1. The gaps belong to the white keys on their left.
    int keyAt(float x, bool includeBlackKeys) const
    {
        // The black keys come first, as they are over the white ones
        for (int key = firstKey_; includeBlackKeys && key < endKey_; ++key) {
            if (isBlack(key) && x >= left(key) && x < left(key) + width(key))
                return key;
        }
        for (int key = firstKey_; key < endKey_; ++key) {
            if (!isBlack(key) && x >= left(key) && x < left(key) + width(key) + gap())
                return key;
        }
        return -1;
    }

    /// Round a length or a position to pixels
    float snap(float length) const { return std::round(length * scale_) / scale_; }

private:
    static constexpr float kBlackKeyWidth = 0.6f; // of the pitch of the white ones

    static int whiteKeysBelow(int key)
    {
        constexpr int before[12] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
        return key / 12 * 7 + before[key % 12];
    }

    /// Left of a white key, by the number of those below it
    float whiteEdge(int whites) const
    {
        return std::round(static_cast<float>(whites - whiteKeysBelow(firstKey_)) * pitch_);
    }
    float leftPixel(int key) const
    {
        const float edge = whiteEdge(whiteKeysBelow(key));
        return isBlack(key) ? edge - (gap_ + blackWidth_) * 0.5f : edge;
    }

    int firstKey_;
    int endKey_;
    float scale_;
    // In pixels
    float gap_;
    float pitch_; // of the white keys, not rounded
    float blackWidth_;
};

} // namespace sfizz2
