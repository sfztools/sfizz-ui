// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "InstrumentDescription.h"
#include <string>
namespace sfz {
struct Instrument;
}

/// Read what the plugins and their UI show of an instrument
InstrumentDescription describeInstrument(const sfz::Instrument& instrument);

/**
 * @brief Write a description as a concatenation of OSC messages.
 *
 * It can be sent as binary data to the UI, which reads it with
 * `parseDescriptionBlob`.
 */
std::string makeDescriptionBlob(const InstrumentDescription& desc);
