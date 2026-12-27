// SPDX-License-Identifier: BSD-2-Clause

// To preload in the standalone application. The threads of the Vulkan driver read the
// same X connection as the event loop of the window, and can take an event just after
// XPending found nothing, so that the loop waits for data which was already read. This
// makes it happen each time, and stops the application if the loop doesn't come back.

#include <X11/Xlib.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <mutex>
#include <poll.h>
#include <thread>

static std::atomic<int> calls { 0 };
static std::atomic<bool> waiting { false };

static void watch()
{
    using namespace std::chrono_literals;
    for (int last = calls;; last = calls) {
        std::this_thread::sleep_for(1500ms);
        if (waiting && calls == last) {
            std::fputs("The event loop doesn't see the events which another thread read\n", stderr);
            std::_Exit(1);
        }
    }
}

extern "C" __attribute__((visibility("default"))) int XPending(Display* display)
{
    static const auto next = reinterpret_cast<int (*)(Display*)>(dlsym(RTLD_NEXT, "XPending"));
    static int emptyCalls = 0;
    waiting = false;
    ++calls;
    const int count = next(display);
    if (count != 0) {
        emptyCalls = 0;
        return count;
    }
    // The first call ends the loop on the events, the second one is before the wait
    if (++emptyCalls >= 2) {
        static std::once_flag started;
        std::call_once(started, [] { std::thread(watch).detach(); });
        emptyCalls = 0;
        pollfd fd { ConnectionNumber(display), POLLIN, 0 };
        poll(&fd, 1, 100);
        if (XEventsQueued(display, QueuedAfterReading) > 0)
            waiting = true;
    }
    return 0;
}
