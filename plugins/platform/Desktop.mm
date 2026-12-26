// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Desktop.h"
#import <AppKit/AppKit.h>
#import <CoreServices/CoreServices.h>

namespace sfizz2 {

namespace {

    NSString* toNS(const std::string& text)
    {
        NSString* converted = [NSString stringWithUTF8String:text.c_str()];
        return converted ? converted : @"";
    }

} // namespace

struct FileDialog::Impl {
    NSSavePanel* panel = nil;
    bool closed = false;
    std::string path;
};

FileDialog::FileDialog(const Request& request, std::function<void(const std::string&)> done)
    : impl_(new Impl)
    , done_(std::move(done))
{
    if (request.kind == Kind::Save) {
        impl_->panel = [NSSavePanel savePanel];
    } else {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = request.kind == Kind::Open;
        panel.canChooseDirectories = request.kind == Kind::Folder;
        panel.canCreateDirectories = YES;
        impl_->panel = panel;
    }
    impl_->panel.message = toNS(request.title);
    if (!request.folder.empty())
        impl_->panel.directoryURL = [NSURL fileURLWithPath:toNS(request.folder) isDirectory:YES];
    if (!request.extension.empty()) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        impl_->panel.allowedFileTypes = @[ toNS(request.extension) ];
#pragma clang diagnostic pop
    }

    // Some hosts, such as Reaper, keep the windows of the plugins above the normal
    // ones, and the dialog would open behind them
    NSWindow* window = ((__bridge NSView*)request.window).window;
    if (window && window.level > NSNormalWindowLevel)
        impl_->panel.level = window.level + 1;

    Impl* impl = impl_.get();
    const std::weak_ptr<bool> alive = alive_;
    NSSavePanel* panel = impl_->panel;
    [panel beginWithCompletionHandler:^(NSModalResponse response) {
        if (alive.expired())
            return;
        if (response == NSModalResponseOK && panel.URL)
            impl->path = panel.URL.fileSystemRepresentation;
        impl->closed = true;
    }];
}

FileDialog::~FileDialog()
{
    alive_.reset();
    if (impl_ && !impl_->closed)
        [impl_->panel cancel:nil];
}

bool FileDialog::update()
{
    if (!impl_ || !impl_->closed)
        return impl_ != nullptr;
    const std::string path = impl_->path;
    impl_.reset();
    if (!path.empty())
        done_(path);
    return false;
}

void openInEditor(const std::string& path)
{
    // SFZ files are often associated with a player, so look for a text editor
    NSURL* file = [NSURL fileURLWithPath:toNS(path)];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    NSURL* editor = (__bridge_transfer NSURL*)LSCopyDefaultApplicationURLForContentType(kUTTypePlainText, kLSRolesEditor, nil);
#pragma clang diagnostic pop
    if (editor)
        [[NSWorkspace sharedWorkspace] openURLs:@[ file ]
                           withApplicationAtURL:editor
                                  configuration:[NSWorkspaceOpenConfiguration configuration]
                              completionHandler:nil];
    else
        [[NSWorkspace sharedWorkspace] openURL:file];
}

void openFolder(const std::string& path)
{
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:toNS(path) isDirectory:YES]];
}

void openUrl(const std::string& url)
{
    [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:toNS(url)]];
}

} // namespace sfizz2
