// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "LoadLog.h"
#include <cstring>
#include <utility>

namespace sfizz2 {

namespace {

    // The synth cuts long messages at a number of bytes, which can be in the
    // middle of a character.
    void removePartialCharacter(std::string& text)
    {
        size_t start = text.size();
        while (start > 0 && text.size() - start < 3 && (static_cast<unsigned char>(text[start - 1]) & 0xc0) == 0x80)
            --start;
        if (start == 0)
            return;
        const auto lead = static_cast<unsigned char>(text[start - 1]);
        const size_t expected = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3
            : lead >= 0xc0                                      ? 2
                                                                : 1;
        if (text.size() - (start - 1) < expected)
            text.resize(start - 1);
    }

} // namespace

LoadLog::LoadLog()
    : client_(sfizz_create_client(this))
{
    sfizz_set_receive_callback(client_.get(), [](void* data, int, const char* path, const char* sig, const sfizz_arg_t* args) {
        LoadLog& self = *static_cast<LoadLog*>(data);
        if (sig[0] == 's' && std::this_thread::get_id() != self.audioThread_.load(std::memory_order_relaxed))
            self.add(std::strcmp(path, SFIZZ_PATH_LOG_ERROR) ? LogLevel::Warning : LogLevel::Error, args[0].s);
    });
}

void LoadLog::begin(sfizz_synth_t* synth)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        problems_.clear();
        known_.clear();
        count_ = 0;
    }
    sfizz_subscribe(synth, SFIZZ_PATH_LOG_WARNING, client_.get());
    sfizz_subscribe(synth, SFIZZ_PATH_LOG_ERROR, client_.get());
}

void LoadLog::end(sfizz_synth_t* synth)
{
    sfizz_unsubscribe(synth, SFIZZ_PATH_LOG_WARNING);
    sfizz_unsubscribe(synth, SFIZZ_PATH_LOG_ERROR);
    std::lock_guard<std::mutex> lock(mutex_);
    known_ = {}; // frees the memory
}

void LoadLog::add(LogLevel level, std::string text)
{
    removePartialCharacter(text);
    std::lock_guard<std::mutex> lock(mutex_);
    // Such as a missing sample, which each of its regions reports
    if (!known_.insert(text).second)
        return;
    ++count_;
    if (problems_.size() < kMaxProblems)
        problems_.push_back({ level, std::move(text) });
}

} // namespace sfizz2
