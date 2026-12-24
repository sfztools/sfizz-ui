// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <string>
struct sfizz_synth_t;
namespace sfizz2 {
class LoadLog;
}

/**
 * @brief Produce a description of the currently loaded instrument in the synth,
 *        in the form of a concatenation of OSC messages.
 *
 * The problems met while loading are added in the same format. It can be sent as
 * binary data to the UI, which reads it with `parseDescriptionBlob`.
 */
std::string getDescriptionBlob(sfizz_synth_t* handle, const sfizz2::LoadLog& loadLog);
