// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <string>

struct InstrumentDescription;

namespace sfizz2 {

/**
 * @brief The names of the keys and controllers of an instrument, as a MIDI Name
 *        Document. This is what the midnam extension of Ardour exchanges.
 * @param model Name which identifies the instance of the plugin
 */
std::string midnamDocument(const InstrumentDescription& instrument, const std::string& model);

} // namespace sfizz2
