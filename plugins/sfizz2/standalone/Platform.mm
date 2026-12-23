// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Platform.h"
#include "plugin/Filesystem.h"
#include <cstdlib>
#import <AppKit/AppKit.h>

namespace sfizz2 {

std::string sessionPath()
{
    const char* home = std::getenv("HOME");
    return home ? (fs::path(home) / "Library" / "Application Support" / "SFZTools" / "sfizz" / "standalone.session").u8string() : std::string();
}

// Visage makes no menu, without which there are no shortcuts to hide and quit
void setUpWindow(void*)
{
    NSMenu* menu = [[NSMenu alloc] init];
    [menu addItemWithTitle:@"Hide sfizz" action:@selector(hide:) keyEquivalent:@"h"];
    NSMenuItem* others = [menu addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
    others.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [menu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"Quit sfizz" action:@selector(terminate:) keyEquivalent:@"q"];

    NSMenuItem* item = [[NSMenuItem alloc] init];
    item.submenu = menu;
    NSMenu* bar = [[NSMenu alloc] init];
    [bar addItem:item];
    [NSApplication sharedApplication].mainMenu = bar;
}

} // namespace sfizz2
