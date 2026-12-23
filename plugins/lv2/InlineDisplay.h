// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Inline Display (Ardour, Mixbus, Carla): a small status view in the mixer strip.

#pragma once

#include <ardour/lv2_extensions.h>

#include <cstdint>
#include <string>
#include <vector>

namespace sfizz2 {

struct DisplayInfo {
    enum Tone { kNormal,
        kBypassed,
        kError };

    std::string title; // instrument name
    std::string detail; // second line: bypass, load error or tuning
    Tone tone = kNormal;
    int activeVoices = 0;
    int maxVoices = 1;
};

// Renders into a buffer it owns, valid until the next call.
class InlineDisplayRenderer {
public:
    LV2_Inline_Display_Image_Surface* render(const DisplayInfo& info, uint32_t maxWidth, uint32_t maxHeight);

private:
    std::vector<uint32_t> pixels_;
    LV2_Inline_Display_Image_Surface surface_ {};
};

} // namespace sfizz2
