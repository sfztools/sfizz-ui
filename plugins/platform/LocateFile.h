// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <string>

namespace sfizz2 {

/// The files of a session may have moved, or come from another computer. If this
/// one is missing, look for it in the SFZ folders. It doesn't change if it is not
/// found. Also used by the LV2 plugin, in C++17.
void locateFile(std::string& file);

} // namespace sfizz2
