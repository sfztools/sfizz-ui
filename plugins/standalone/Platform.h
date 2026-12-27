// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <string>
#include <vector>

namespace sfizz2 {

/// The arguments of the command line without the name of the program, in UTF-8
std::vector<std::string> commandLine(int argc, char* argv[]);

/// Where the session is saved, or empty
std::string sessionPath();

/// Tell why the application can't run, where the user will see it
void showError(const std::string& text);

/// What the system expects from an application with a window, once it is open
void setUpWindow(void* nativeWindow);

#if !defined(_WIN32) && !defined(__APPLE__)
/// The letter at the same place on a US keyboard, from the one which is typed, or 0
char usLetter(char typed);
#endif

} // namespace sfizz2
