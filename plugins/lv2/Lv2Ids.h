// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <cstdint>

#define SFIZZ2_URI "https://sfztools.github.io/plugins/sfizz-2"
#define SFIZZ2_MULTI_URI SFIZZ2_URI "-multi"

// Properties, which can be read and written with patch:Get and patch:Set. The
// controllers from #cc128 to #cc511 are also properties. Those before are set
// with MIDI events; their properties, from #cc000, are only in the state.
#define SFIZZ2__sfzFile SFIZZ2_URI "#sfzfile"
#define SFIZZ2__scalaFile SFIZZ2_URI "#scalafile"
#define SFIZZ2__kbmFile SFIZZ2_URI "#kbmfile"
#define SFIZZ2__description SFIZZ2_URI "#description"
#define SFIZZ2__lastKeyswitch SFIZZ2_URI "#last_keyswitch" // only in the state

// Between the plugin and its UI. The UI sets the property #ui_active to true to
// receive the messages of the synth and the audio levels.
#define SFIZZ2__uiActive SFIZZ2_URI "#ui_active" // atom:Bool
#define SFIZZ2__OSCBlob SFIZZ2_URI "#OSCBlob" // OSC message, both ways
#define SFIZZ2__AudioLevels SFIZZ2_URI "#AudioLevels" // body of an atom:Vector of atom:Float: RMS of the channels, then their peaks
#define SFIZZ2__KeysDown SFIZZ2_URI "#KeysDown" // two 64-bit masks of the keys held
#define SFIZZ2__FilesFailed SFIZZ2_URI "#FilesFailed" // 32-bit mask of the `FileKind` which could not be loaded
#define SFIZZ2__ControllerValue SFIZZ2_URI "#ControllerValue" // a `ControllerValue`, for those which are not properties, both ways
#define SFIZZ2__DescriptionPart SFIZZ2_URI "#DescriptionPart" // a `DescriptionPart`, then its bytes
#define SFIZZ2_UI_URI SFIZZ2_URI "#ui"

// Plugins of sfizz 1, which sessions still refer to
#define SFIZZ1_URI "http://sfztools.github.io/sfizz"
#define SFIZZ1_MULTI_URI SFIZZ1_URI "-multi"
#define SFIZZ1__sfzFile SFIZZ1_URI ":sfzfile"
#define SFIZZ1__scalaFile SFIZZ1_URI ":tuningfile"
#define SFIZZ1__description SFIZZ1_URI ":description"
#define SFIZZ1__lastKeyswitch SFIZZ1_URI ":last_keyswitch"

namespace sfizz2 {

/// First controller which is a property in the description of the plugin
constexpr int kFirstControllerProperty = 128;

/// Value of a controller, for the UI
struct ControllerValue {
    int32_t controller;
    float value;
};

/// Header of a part of the description of the instrument, for the UI
struct DescriptionPart {
    uint32_t serial; // of the description
    uint32_t total; // size of the whole
    uint32_t offset; // of this part
};

} // namespace sfizz2
