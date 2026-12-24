// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "sfizz/Config.h"
#include "sfizz/utility/bit_array/BitArray.h"
#include <absl/strings/string_view.h>
#include <string>
#include <array>
#include <iosfwd>
#include <vector>

/**
 * @brief Keys on which samples play, with their root key.
 *
 * Several samples can share one, such as velocity layers.
 */
struct KeySpan {
    int low {};
    int high {};
    int root { -1 }; ///< -1 if it is not one of these keys
    int keyswitchLow { -1 }; ///< key switches (`sw_last`) which select it, or -1 for all
    int keyswitchHigh { -1 };

    bool selectedBy(int keyswitch) const
    {
        return keyswitchLow < 0 || (keyswitch >= keyswitchLow && keyswitch <= keyswitchHigh);
    }
};

/**
 * @brief Keys with the same number of velocity layers and round robins.
 *
 * There is none for the keys which have a single sample.
 */
struct KeyLayers {
    int keyswitch { -1 }; ///< the current one, or -1 when there is none
    int low {};
    int high {};
    int velocityLayers { 1 };
    int roundRobins { 1 }; ///< or random samples
};

/**
 * @brief Description of user-interactible elements of the SFZ instrument
 */
struct InstrumentDescription {
    uint32_t numRegions {};
    uint32_t numGroups {};
    uint32_t numMasters {};
    uint32_t numCurves {};
    uint32_t numSamples {};
    std::string rootPath;
    std::string image;
    std::string image_controls;
    BitArray<128> keyUsed {};
    BitArray<128> keyswitchUsed {};
    BitArray<128> sustainOrSostenuto {};
    BitArray<sfz::config::numCCs> ccUsed {};
    std::array<std::string, 128> keyLabel {};
    std::array<std::string, 128> keyswitchLabel {};
    std::array<std::string, sfz::config::numCCs> ccLabel {};
    std::vector<KeySpan> keySpans;
    std::vector<KeySpan> playedKeys; // by samples or not, only if it depends on the key switch
    std::vector<KeyLayers> keyLayers;
    std::array<float, sfz::config::numCCs> ccDefault {};
    std::array<float, sfz::config::numCCs> ccValue {};
    /// Errors and warnings of the last load, without duplicates. Only the first ones.
    std::vector<std::string> problems;
    uint32_t numProblems {}; // all of them
    std::vector<std::string> unsupportedOpcodes;
};

/**
 * @brief Extract the information from the OSC messages of `getDescriptionBlob`
 *        and rearrange it in a structured form.
 */
InstrumentDescription parseDescriptionBlob(absl::string_view blob);

/**
 * @brief Whether a controller is among those of the instrument, to show first.
 *
 * The volume and the pan are not, unless they have another role.
 */
bool isInstrumentControl(const InstrumentDescription& desc, int cc);

/**
 * @brief Display the description in human-readable format.
 */
std::ostream& operator<<(std::ostream& os, const InstrumentDescription& desc);
