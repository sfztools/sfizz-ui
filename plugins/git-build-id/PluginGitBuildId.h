// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#if defined(__cplusplus)
extern "C" {
#endif

/**
 * @brief Short identifier of the current head commit.
 * This generated identifier is empty if the build is not from a Git repository.
 */
extern const char* PluginGitBuildId;

/**
 * @brief Version of sfizz 2, such as `2.0.0`.
 * The builds of commits without the tag of this version add `-dev-` and the
 * identifier of the commit, such as `2.0.0-dev-1a2b3c4`.
 */
extern const char* const PluginVersion;

#if defined(__cplusplus)
} // extern "C"
#endif
