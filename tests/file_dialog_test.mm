// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests that the file dialogs of macOS open above the window of the plugin

#include "platform/Desktop.h"
#import <AppKit/AppKit.h>
#include <cstdio>
#include <string>

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return false;                                               \
        }                                                               \
    } while (0)

namespace {

using sfizz2::FileDialog;

void runEvents(double seconds)
{
    NSDate* end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:end inMode:NSDefaultRunLoopMode dequeue:YES])
        [NSApp sendEvent:event];
}

NSWindow* visiblePanel()
{
    for (NSWindow* window in NSApp.windows) {
        if ([window isKindOfClass:[NSSavePanel class]] && window.visible)
            return window;
    }
    return nil;
}

/// Whether a window is in front of another one on the screen
bool isAbove(NSWindow* window, NSWindow* other)
{
    // From front to back
    NSArray<NSNumber*>* numbers = [NSWindow windowNumbersWithOptions:0];
    const NSUInteger index = [numbers indexOfObject:@(window.windowNumber)];
    const NSUInteger otherIndex = [numbers indexOfObject:@(other.windowNumber)];
    return index != NSNotFound && otherIndex != NSNotFound && index < otherIndex;
}

bool testDialog(FileDialog::Kind kind, NSWindowLevel level)
{
    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 800, 600)
                                                   styleMask:NSWindowStyleMaskTitled
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.releasedWhenClosed = NO;
    window.level = level;
    [window makeKeyAndOrderFront:nil];
    runEvents(0.2);

    FileDialog::Request request;
    request.kind = kind;
    request.title = "Test";
    request.extension = kind == FileDialog::Kind::Folder ? "" : "sfz";
    request.window = (__bridge void*)window.contentView;
    {
        FileDialog dialog(request, [](const std::string&) {});
        for (int i = 0; i < 100 && !visiblePanel(); ++i)
            runEvents(0.1);
        runEvents(0.5);

        NSWindow* panel = visiblePanel();
        CHECK(panel);
        if (level > NSNormalWindowLevel) {
            CHECK(panel.level > window.level);
            // A click on the plugin leaves the dialog in front
            [window makeKeyAndOrderFront:nil];
            runEvents(0.2);
            CHECK(isAbove(panel, window));
        } else {
            CHECK(panel.level == NSNormalWindowLevel);
        }
    }
    runEvents(0.5);
    CHECK(!visiblePanel());
    [window close];
    return true;
}

} // namespace

int main()
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        if (NSScreen.screens.count == 0) {
            std::printf("Skipped: there is no screen\n");
            return 77;
        }
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];

        bool ok = true;
        for (const auto kind : { FileDialog::Kind::Open, FileDialog::Kind::Save, FileDialog::Kind::Folder }) {
            for (const NSWindowLevel level : { NSNormalWindowLevel, NSNormalWindowLevel + 1, NSFloatingWindowLevel }) {
                if (!testDialog(kind, level)) {
                    std::printf("Failed: kind %d, level %d\n", static_cast<int>(kind), static_cast<int>(level));
                    ok = false;
                }
            }
        }
        if (ok)
            std::printf("All the tests passed\n");
        return ok ? 0 : 1;
    }
}
