// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "sfizz/RTSemaphore.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace sfizz2 {

/**
 * @brief Thread which handles the messages of the audio thread, in order, and
 *        what the main thread does not want to wait for
 */
class Worker {
public:
    using Handler = std::function<void(const void*, uint32_t)>;

    explicit Worker(Handler handler)
        : handler_(std::move(handler))
        , buffer_(kCapacity)
        , thread_([this] { run(); })
    {
    }
    ~Worker()
    {
        quit_ = true;
        semaphore_.post();
        thread_.join();
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    /**
     * @brief Send a message without waiting. Only one thread may do it at a time.
     * @return false if there is no room left
     */
    bool send(const void* data, uint32_t size)
    {
        const size_t write = write_.load(std::memory_order_relaxed);
        if (sizeof(size) + size > kCapacity - (write - read_.load(std::memory_order_acquire)))
            return false;
        copyIn(write, &size, sizeof(size));
        copyIn(write + sizeof(size), data, size);
        write_.store(write + sizeof(size) + size, std::memory_order_release);
        semaphore_.post();
        return true;
    }

    /// Run a function, before the messages which are not handled yet. Not for the
    /// audio thread, unlike `send`.
    void post(std::function<void()> task)
    {
        ++numTasks_; // first, so that `wait` can't miss it
        {
            std::lock_guard<std::mutex> lock(tasksMutex_);
            tasks_.push_back(std::move(task));
        }
        semaphore_.post();
    }

    /// Wait until all the messages are handled, and all the functions called
    void wait() const
    {
        while (numTasks_ > 0 || read_.load(std::memory_order_acquire) != write_.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::microseconds(100));
    }

private:
    static constexpr size_t kCapacity = 1 << 16; // power of 2, since positions wrap around

    void run()
    {
        std::vector<char> message;
        while (true) {
            semaphore_.wait();
            if (quit_)
                return;
            if (runTask())
                continue;
            // The position only moves once the message is handled, see `wait`
            const size_t read = read_.load(std::memory_order_relaxed);
            uint32_t size;
            copyOut(read, &size, sizeof(size));
            message.resize(size);
            copyOut(read + sizeof(size), message.data(), size);
            handler_(message.data(), size);
            read_.store(read + sizeof(size) + size, std::memory_order_release);
        }
    }

    bool runTask()
    {
        std::function<void()> task;
        {
            std::lock_guard<std::mutex> lock(tasksMutex_);
            if (tasks_.empty())
                return false;
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }
        task();
        --numTasks_;
        return true;
    }

    void copyIn(size_t position, const void* data, size_t size)
    {
        const size_t offset = position % kCapacity;
        const size_t first = std::min(size, kCapacity - offset);
        std::memcpy(&buffer_[offset], data, first);
        std::memcpy(&buffer_[0], static_cast<const char*>(data) + first, size - first);
    }
    void copyOut(size_t position, void* data, size_t size) const
    {
        const size_t offset = position % kCapacity;
        const size_t first = std::min(size, kCapacity - offset);
        std::memcpy(data, &buffer_[offset], first);
        std::memcpy(static_cast<char*>(data) + first, &buffer_[0], size - first);
    }

    Handler handler_;
    std::vector<char> buffer_;
    std::atomic<size_t> write_ { 0 };
    std::atomic<size_t> read_ { 0 };
    std::mutex tasksMutex_;
    std::deque<std::function<void()>> tasks_;
    std::atomic<int> numTasks_ { 0 }; // with the one which runs
    std::atomic<bool> quit_ { false };
    RTSemaphore semaphore_;
    std::thread thread_; // the last one, since it uses the others
};

} // namespace sfizz2
