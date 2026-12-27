// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sfizz2 {

// Name and default of all the colors, from the design of the UI
#define SFIZZ2_THEME_COLORS(COLOR)     \
    COLOR(background, 0x171e1a)        \
    COLOR(separator, 0x2d3932)         \
    COLOR(text, 0xe3ebe5)              \
    COLOR(label, 0xc5d0c8)             \
    COLOR(warning, 0xf08a4b)           \
    COLOR(secondaryText, 0x9aaa9f)     \
    COLOR(accent, 0x9accab)            \
    COLOR(icon, 0x93a398)              \
    COLOR(iconHovered, 0x26322b)       \
    COLOR(popup, 0x22302a)             \
    COLOR(popupBorder, 0x3f5247)       \
    COLOR(popupLabel, 0xb4c2b8)        \
    COLOR(itemHovered, 0x31443a)       \
    COLOR(itemSelected, 0x2f4438)      \
    COLOR(scrollBar, 0x5a6f62)         \
    COLOR(field, 0x212c26)             \
    COLOR(fieldHovered, 0x2c3a32)      \
    COLOR(fieldIcon, 0x8fa396)         \
    COLOR(dropShade, 0x101512)         \
    COLOR(clipping, 0xe5594f)          \
    COLOR(meterTrack, 0x2d3932)        \
    COLOR(sliderTrack, 0x2c3932)       \
    COLOR(sliderFillStart, 0x355a45)   \
    COLOR(sliderFillEnd, 0x8fcaa5)     \
    COLOR(sliderHandle, 0xe6f6eb)      \
    COLOR(sliderHandleHovered, 0xffffff) \
    COLOR(sliderDefault, 0x71887a)     \
    COLOR(valueHovered, 0x9fdcb5)      \
    COLOR(switchOn, 0x6fa583)          \
    COLOR(switchOnHandle, 0xeaf6ee)    \
    COLOR(switchOff, 0x35433b)         \
    COLOR(switchOffHandle, 0x9aaa9f)   \
    COLOR(stripButton, 0x1d2621)       \
    COLOR(keyswitch, 0x1f2b25)         \
    COLOR(keyswitchLine, 0x8f7c52)     \
    COLOR(keyswitchNote, 0x93a398)     \
    COLOR(activeKeyswitch, 0xecc880)   \
    COLOR(activeKeyswitchText, 0x171e1a) \
    COLOR(activeKeyswitchNote, 0x57451a) \
    COLOR(keyboard, 0x101512)          \
    COLOR(keyRange, 0x4f7a60)          \
    COLOR(keyRangeHovered, 0x86b698)   \
    COLOR(keyRoot, 0xbfe8cc)           \
    COLOR(whiteKey, 0xdfe7e0)          \
    COLOR(whiteKeyUnused, 0x313c35)    \
    COLOR(whiteKeyswitch, 0x8f7c52)    \
    COLOR(hoveredKeyswitch, 0xc0a86f)  \
    COLOR(blackKey, 0x141a16)          \
    COLOR(blackKeyUnused, 0x262f2a)    \
    COLOR(blackKeyswitch, 0x5b4c2b)    \
    COLOR(pressedKey, 0x9accab)        \
    COLOR(pressedKeyUnused, 0x3f4c44)  \
    COLOR(octaveText, 0x56635b)        \
    COLOR(octaveTextUnused, 0x8f9f95)  \
    COLOR(octaveTextKeyswitch, 0x2a2312) \
    COLOR(octaveTextActive, 0x6d5726)  \
    COLOR(octaveTextPressed, 0x33483b) \
    COLOR(octaveTextPressedUnused, 0xa9b8ae)

/**
 * @brief Colors of the UI, as ARGB
 *
 * A theme of the user is an XML file, which can give only some of them:
 *
 *     <sfizz-theme>
 *       <color name="background">#171e1a</color>
 *     </sfizz-theme>
 */
struct Theme {
#define SFIZZ2_COLOR(name, value) uint32_t name = 0xff000000 | value;
    SFIZZ2_THEME_COLORS(SFIZZ2_COLOR)
#undef SFIZZ2_COLOR

    /// The default one, if it can't be loaded
    static Theme load(const std::string& name);
    /// The default one comes first
    static std::vector<std::string> names();

    static std::string currentName();
    static void setCurrentName(const std::string& name);
};

} // namespace sfizz2
