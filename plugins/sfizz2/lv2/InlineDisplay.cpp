// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Inline Display (Ardour, Mixbus, Carla): a small status view in the mixer strip.

#include "InlineDisplay.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace sfizz2 {
namespace {

    constexpr uint32_t rgb(uint8_t r, uint8_t g, uint8_t b)
    {
        return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    }

    // 5x7 font for the printable ASCII characters 0x20..0x7E. Each glyph is 5 columns, the
    // least significant bit being the top row.
    constexpr uint8_t kFont5x7[95][5] = {
        { 0x00, 0x00, 0x00, 0x00, 0x00 }, // ' '
        { 0x00, 0x00, 0x5F, 0x00, 0x00 }, // '!'
        { 0x00, 0x07, 0x00, 0x07, 0x00 }, // '"'
        { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, // '#'
        { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, // '$'
        { 0x23, 0x13, 0x08, 0x64, 0x62 }, // '%'
        { 0x36, 0x49, 0x55, 0x22, 0x50 }, // '&'
        { 0x00, 0x05, 0x03, 0x00, 0x00 }, // '''
        { 0x00, 0x1C, 0x22, 0x41, 0x00 }, // '('
        { 0x00, 0x41, 0x22, 0x1C, 0x00 }, // ')'
        { 0x14, 0x08, 0x3E, 0x08, 0x14 }, // '*'
        { 0x08, 0x08, 0x3E, 0x08, 0x08 }, // '+'
        { 0x00, 0x50, 0x30, 0x00, 0x00 }, // ','
        { 0x08, 0x08, 0x08, 0x08, 0x08 }, // '-'
        { 0x00, 0x60, 0x60, 0x00, 0x00 }, // '.'
        { 0x20, 0x10, 0x08, 0x04, 0x02 }, // '/'
        { 0x3E, 0x51, 0x49, 0x45, 0x3E }, // '0'
        { 0x00, 0x42, 0x7F, 0x40, 0x00 }, // '1'
        { 0x42, 0x61, 0x51, 0x49, 0x46 }, // '2'
        { 0x21, 0x41, 0x45, 0x4B, 0x31 }, // '3'
        { 0x18, 0x14, 0x12, 0x7F, 0x10 }, // '4'
        { 0x27, 0x45, 0x45, 0x45, 0x39 }, // '5'
        { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, // '6'
        { 0x01, 0x71, 0x09, 0x05, 0x03 }, // '7'
        { 0x36, 0x49, 0x49, 0x49, 0x36 }, // '8'
        { 0x06, 0x49, 0x49, 0x29, 0x1E }, // '9'
        { 0x00, 0x36, 0x36, 0x00, 0x00 }, // ':'
        { 0x00, 0x56, 0x36, 0x00, 0x00 }, // ';'
        { 0x08, 0x14, 0x22, 0x41, 0x00 }, // '<'
        { 0x14, 0x14, 0x14, 0x14, 0x14 }, // '='
        { 0x00, 0x41, 0x22, 0x14, 0x08 }, // '>'
        { 0x02, 0x01, 0x51, 0x09, 0x06 }, // '?'
        { 0x32, 0x49, 0x79, 0x41, 0x3E }, // '@'
        { 0x7E, 0x11, 0x11, 0x11, 0x7E }, // 'A'
        { 0x7F, 0x49, 0x49, 0x49, 0x36 }, // 'B'
        { 0x3E, 0x41, 0x41, 0x41, 0x22 }, // 'C'
        { 0x7F, 0x41, 0x41, 0x22, 0x1C }, // 'D'
        { 0x7F, 0x49, 0x49, 0x49, 0x41 }, // 'E'
        { 0x7F, 0x09, 0x09, 0x09, 0x01 }, // 'F'
        { 0x3E, 0x41, 0x49, 0x49, 0x7A }, // 'G'
        { 0x7F, 0x08, 0x08, 0x08, 0x7F }, // 'H'
        { 0x00, 0x41, 0x7F, 0x41, 0x00 }, // 'I'
        { 0x20, 0x40, 0x41, 0x3F, 0x01 }, // 'J'
        { 0x7F, 0x08, 0x14, 0x22, 0x41 }, // 'K'
        { 0x7F, 0x40, 0x40, 0x40, 0x40 }, // 'L'
        { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, // 'M'
        { 0x7F, 0x04, 0x08, 0x10, 0x7F }, // 'N'
        { 0x3E, 0x41, 0x41, 0x41, 0x3E }, // 'O'
        { 0x7F, 0x09, 0x09, 0x09, 0x06 }, // 'P'
        { 0x3E, 0x41, 0x51, 0x21, 0x5E }, // 'Q'
        { 0x7F, 0x09, 0x19, 0x29, 0x46 }, // 'R'
        { 0x46, 0x49, 0x49, 0x49, 0x31 }, // 'S'
        { 0x01, 0x01, 0x7F, 0x01, 0x01 }, // 'T'
        { 0x3F, 0x40, 0x40, 0x40, 0x3F }, // 'U'
        { 0x1F, 0x20, 0x40, 0x20, 0x1F }, // 'V'
        { 0x3F, 0x40, 0x38, 0x40, 0x3F }, // 'W'
        { 0x63, 0x14, 0x08, 0x14, 0x63 }, // 'X'
        { 0x07, 0x08, 0x70, 0x08, 0x07 }, // 'Y'
        { 0x61, 0x51, 0x49, 0x45, 0x43 }, // 'Z'
        { 0x00, 0x7F, 0x41, 0x41, 0x00 }, // '['
        { 0x02, 0x04, 0x08, 0x10, 0x20 }, // '\'
        { 0x00, 0x41, 0x41, 0x7F, 0x00 }, // ']'
        { 0x04, 0x02, 0x01, 0x02, 0x04 }, // '^'
        { 0x40, 0x40, 0x40, 0x40, 0x40 }, // '_'
        { 0x00, 0x01, 0x02, 0x04, 0x00 }, // '`'
        { 0x20, 0x54, 0x54, 0x54, 0x78 }, // 'a'
        { 0x7F, 0x48, 0x44, 0x44, 0x38 }, // 'b'
        { 0x38, 0x44, 0x44, 0x44, 0x20 }, // 'c'
        { 0x38, 0x44, 0x44, 0x48, 0x7F }, // 'd'
        { 0x38, 0x54, 0x54, 0x54, 0x18 }, // 'e'
        { 0x08, 0x7E, 0x09, 0x01, 0x02 }, // 'f'
        { 0x0C, 0x52, 0x52, 0x52, 0x3E }, // 'g'
        { 0x7F, 0x08, 0x04, 0x04, 0x78 }, // 'h'
        { 0x00, 0x44, 0x7D, 0x40, 0x00 }, // 'i'
        { 0x20, 0x40, 0x44, 0x3D, 0x00 }, // 'j'
        { 0x7F, 0x10, 0x28, 0x44, 0x00 }, // 'k'
        { 0x00, 0x41, 0x7F, 0x40, 0x00 }, // 'l'
        { 0x7C, 0x04, 0x18, 0x04, 0x78 }, // 'm'
        { 0x7C, 0x08, 0x04, 0x04, 0x78 }, // 'n'
        { 0x38, 0x44, 0x44, 0x44, 0x38 }, // 'o'
        { 0x7C, 0x14, 0x14, 0x14, 0x08 }, // 'p'
        { 0x08, 0x14, 0x14, 0x18, 0x7C }, // 'q'
        { 0x7C, 0x08, 0x04, 0x04, 0x08 }, // 'r'
        { 0x48, 0x54, 0x54, 0x54, 0x20 }, // 's'
        { 0x04, 0x3F, 0x44, 0x40, 0x20 }, // 't'
        { 0x3C, 0x40, 0x40, 0x20, 0x7C }, // 'u'
        { 0x1C, 0x20, 0x40, 0x20, 0x1C }, // 'v'
        { 0x3C, 0x40, 0x30, 0x40, 0x3C }, // 'w'
        { 0x44, 0x28, 0x10, 0x28, 0x44 }, // 'x'
        { 0x0C, 0x50, 0x50, 0x50, 0x3C }, // 'y'
        { 0x44, 0x64, 0x54, 0x4C, 0x44 }, // 'z'
        { 0x00, 0x08, 0x36, 0x41, 0x00 }, // '{'
        { 0x00, 0x00, 0x7F, 0x00, 0x00 }, // '|'
        { 0x00, 0x41, 0x36, 0x08, 0x00 }, // '}'
        { 0x10, 0x08, 0x08, 0x10, 0x08 }, // '~'
    };

    constexpr int kGlyphAdvance = 6;

    struct Canvas {
        uint32_t* data;
        int width;
        int height;

        void fill_rect(int x, int y, int w, int h, uint32_t color)
        {
            const int x0 = std::max(0, x);
            const int y0 = std::max(0, y);
            const int x1 = std::min(width, x + w);
            const int y1 = std::min(height, y + h);
            for (int py = y0; py < y1; ++py)
                std::fill(data + py * width + x0, data + py * width + std::max(x0, x1), color);
        }

        void draw_rect(int x, int y, int w, int h, uint32_t color)
        {
            fill_rect(x, y, w, 1, color);
            fill_rect(x, y + h - 1, w, 1, color);
            fill_rect(x, y, 1, h, color);
            fill_rect(x + w - 1, y, 1, h, color);
        }

        // Draws as much of the text as fits before max_x, ending with ".." if it was cut.
        void draw_text(int x, int y, const std::string& text, int max_x, uint32_t color)
        {
            const int max_chars = std::max(0, (max_x - x + 1) / kGlyphAdvance);
            std::string shown = text;
            if (static_cast<int>(shown.size()) > max_chars)
                shown = (max_chars > 2) ? shown.substr(0, max_chars - 2) + ".." : shown.substr(0, max_chars);

            for (unsigned char ch : shown) {
                if (ch < 0x20 || ch > 0x7E)
                    ch = '?';
                const uint8_t* glyph = kFont5x7[ch - 0x20];
                for (int col = 0; col < 5; ++col)
                    for (int row = 0; row < 7; ++row)
                        if (glyph[col] & (1u << row))
                            fill_rect(x + col, y + row, 1, 1, color);
                x += kGlyphAdvance;
            }
        }
    };

    // Meter colour by voice load: green, then yellow from 60%, red from 85%.
    uint32_t voice_load_color(float ratio)
    {
        if (ratio >= 0.85f)
            return rgb(232, 86, 86);
        if (ratio >= 0.60f)
            return rgb(236, 184, 72);
        return rgb(72, 196, 152);
    }

} // namespace

LV2_Inline_Display_Image_Surface* InlineDisplayRenderer::render(const DisplayInfo& info, uint32_t maxWidth,
    uint32_t maxHeight)
{
    if (maxWidth < 24 || maxHeight < 24)
        return nullptr;

    const int width = static_cast<int>(std::min<uint32_t>(maxWidth, 512));
    const int height = static_cast<int>(std::min<uint32_t>(maxHeight, 40));
    pixels_.resize(static_cast<size_t>(width) * height);
    Canvas canvas { pixels_.data(), width, height };

    const bool bypassed = (info.tone == DisplayInfo::kBypassed);
    const bool error = (info.tone == DisplayInfo::kError);
    const uint32_t text_color = bypassed ? rgb(145, 152, 165) : rgb(235, 240, 247);
    const uint32_t dim_color = rgb(156, 170, 190);

    canvas.fill_rect(0, 0, width, height, bypassed ? rgb(26, 28, 33) : rgb(28, 33, 41));
    canvas.draw_rect(0, 0, width, height, error ? rgb(190, 65, 65) : rgb(56, 66, 82));

    // Status dot and instrument name
    canvas.fill_rect(5, 6, 4, 5, bypassed ? rgb(120, 126, 138) : error ? rgb(235, 78, 78)
                                                                       : rgb(76, 204, 140));
    canvas.draw_text(12, 5, info.title, width - 4, text_color);

    // Voice meter, with the voice count on its right
    const int bar_h = 7;
    const int bar_y = height - bar_h - 4;
    const int maxVoices = std::max(1, info.maxVoices);
    const int voices = std::clamp(info.activeVoices, 0, maxVoices);
    char count[24];
    std::snprintf(count, sizeof(count), "%d/%d", voices, maxVoices);
    const int count_x = width - static_cast<int>(std::strlen(count)) * kGlyphAdvance - 3;
    const int bar_x = 5;
    const int bar_w = std::max(8, count_x - bar_x - 4);

    canvas.fill_rect(bar_x, bar_y, bar_w, bar_h, rgb(18, 22, 28));
    canvas.draw_rect(bar_x, bar_y, bar_w, bar_h, rgb(46, 54, 68));
    const float ratio = static_cast<float>(voices) / static_cast<float>(maxVoices);
    const int fill_w = (voices > 0) ? std::max(1, static_cast<int>(ratio * (bar_w - 2) + 0.5f)) : 0;
    if (fill_w > 0 && !bypassed)
        canvas.fill_rect(bar_x + 1, bar_y + 1, fill_w, bar_h - 2, voice_load_color(ratio));
    if (count_x > bar_x + 10)
        canvas.draw_text(count_x, bar_y, count, width - 2, dim_color);

    // Detail line, when there is room for it between the name and the meter
    if (!info.detail.empty() && bar_y >= 25) {
        const uint32_t color = error ? rgb(242, 108, 108) : bypassed ? rgb(230, 176, 86)
                                                                     : dim_color;
        canvas.draw_text(5, 15, info.detail, width - 4, color);
    }

    surface_.data = reinterpret_cast<unsigned char*>(pixels_.data());
    surface_.width = width;
    surface_.height = height;
    surface_.stride = width * static_cast<int>(sizeof(uint32_t));
    return &surface_;
}

} // namespace sfizz2
