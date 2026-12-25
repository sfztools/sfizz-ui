// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "InstrumentDescription.h"
#include <vector>
namespace sfz {
struct Instrument;
}

namespace sfizz2 {

struct KeyMap {
    std::vector<KeySpan> spans;
    std::vector<KeySpan> played;
    std::vector<KeyLayers> layers;
};

/**
 * @brief Find how the samples of the instrument are laid out on the keyboard.
 *
 * It only looks at those which play when a key is pressed. It reads all the
 * regions, and is not for the audio thread.
 */
KeyMap getKeyMap(const sfz::Instrument& instrument);

} // namespace sfizz2
