// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// A thread that calls a function every 100 ms, for the file writing that process() and the host's
// calls must not wait for.
#pragma once

#include <pthread.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace pacmidi {

// start() and stop() are for the host thread, never the audio thread.
class Poller {
public:
    Poller() = default;
    ~Poller() { stop(); }
    Poller(const Poller &) = delete;
    Poller &operator=(const Poller &) = delete;

    void start(std::function<void()> call) {
        if (thread.joinable()) return;
        stopping = false;
        thread = std::thread([this, call = std::move(call)] { run(call); });
    }

    // Ends the thread, after one more call.
    void stop() {
        if (!thread.joinable()) return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        thread.join();
    }

private:
    void run(const std::function<void()> &call) {
        // Not at a real-time priority, whatever the thread that started this one runs at.
        const sched_param normal {};
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &normal);
        std::unique_lock<std::mutex> lock(mutex);
        bool last = false;
        while (!last) {
            // Woken by time: the audio thread, which changes what is watched, must not signal.
            last = wake.wait_for(lock, std::chrono::milliseconds(100), [this] { return stopping; });
            lock.unlock();  // so that stop() never waits for the lock behind a slow write
            call();
            lock.lock();
        }
    }

    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;  // guarded by mutex
};

} // namespace pacmidi
