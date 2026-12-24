// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../core/Types.h"
#include "Parameters.h"
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace sfizz2 {

/// What the user does in the UI
struct UiEvent {
    enum Type {
        BeginEdit,
        Value,
        EndEdit,
        Note,
    } type;
    const Parameter* parameter; // or null
    int key;
    float value; // or the velocity, 0 for a note off
};

/**
 * @brief Brings what the user does in the UI to the audio thread, which has to
 *        handle it as if it came from the host
 */
class UiQueue {
public:
    // --- Thread of the UI

    void send(const UiEvent& event)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events_.push_back(event);
    }

    /// @param loadSerial that of the core, which changes once the file is loaded
    void sendFile(FileKind kind, const std::string& path, uint32_t loadSerial)
    {
        shownFiles_[enumIndex(kind)] = { path, true, loadSerial };
        std::lock_guard<std::mutex> lock(mutex_);
        files_[enumIndex(kind)] = path;
        fileSet_[enumIndex(kind)] = true;
    }

    /// The file which is not loaded yet, for the UI to show it at once, or null
    const std::string* pendingFile(FileKind kind, uint32_t loadSerial)
    {
        ShownFile& file = shownFiles_[enumIndex(kind)];
        file.pending = file.pending && file.loadSerial == loadSerial;
        return file.pending ? &file.path : nullptr;
    }

    // --- Audio thread

    /**
     * @brief Handle what was sent since the last call, or do nothing if the UI
     *        is sending something just now: the next cycle will do it.
     */
    template <class OnFile, class OnEvent>
    void receive(OnFile&& onFile, OnEvent&& onEvent)
    {
        {
            std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
            if (!lock)
                return;
            received_.swap(events_);
            for (FileKind kind : kAllFiles) {
                if (std::exchange(fileSet_[enumIndex(kind)], false))
                    onFile(kind, files_[enumIndex(kind)]);
            }
        }
        for (const UiEvent& event : received_)
            onEvent(event);
        received_.clear();
    }

private:
    struct ShownFile {
        std::string path;
        bool pending = false;
        uint32_t loadSerial = 0;
    };
    ShownFile shownFiles_[kNumFiles]; // thread of the UI

    std::mutex mutex_; // for those below
    std::vector<UiEvent> events_;
    std::string files_[kNumFiles];
    bool fileSet_[kNumFiles] {};

    std::vector<UiEvent> received_; // audio thread
};

} // namespace sfizz2
