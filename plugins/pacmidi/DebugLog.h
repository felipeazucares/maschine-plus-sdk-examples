// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// The debug build's log (#3). process() must not touch the SD card, which can block for a long
// time, so line() only queues the text in memory and a thread of this class writes it out.
#pragma once

#include <pthread.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace pacmidi {

constexpr int kLogLine = 160;  // longest line, with its terminating zero

// A queue of `Lines` lines. line() is for one thread at a time: here the audio thread, or the host
// thread in initialize() and setActive(), which the host does not overlap with process().
// The other methods must not be called from the audio thread.
template <unsigned Lines>
class DebugLog {
    static_assert((Lines & (Lines - 1)) == 0, "Lines must be a power of two");

public:
    explicit DebugLog(const char *path) : path(path) {}
    ~DebugLog() { stop(); }
    DebugLog(const DebugLog &) = delete;
    DebugLog &operator=(const DebugLog &) = delete;

    // Never blocks and never allocates. With the queue full, the line is dropped and counted.
    __attribute__((format(printf, 2, 3))) void line(const char *format, ...) {
        unsigned at = head.load(std::memory_order_relaxed);
        const unsigned used = at - tail.load(std::memory_order_acquire);
        // After a gap, the notice of it takes a slot too, ahead of this line.
        const unsigned needed = dropped.load(std::memory_order_relaxed) ? 2 : 1;
        if (used + needed > Lines) {
            dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (needed == 2)
            if (const unsigned lost = dropped.exchange(0, std::memory_order_relaxed))
                snprintf(slot[at++ % Lines], kLogLine, "%u lines dropped", lost);
        va_list args;
        va_start(args, format);
        vsnprintf(slot[at % Lines], kLogLine, format, args);
        va_end(args);
        head.store(at + 1, std::memory_order_release);
    }

    void start() {
        if (writer.joinable()) return;
        stopping = false;
        writer = std::thread([this] { run(); });
    }

    // Ends the thread, after it has written what is queued.
    void stop() {
        if (!writer.joinable()) return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        writer.join();
    }

    // Appends what is queued to the file. The thread does this; call it only while it is stopped.
    // A file that does not open leaves the lines queued.
    void flush() {
        unsigned at = tail.load(std::memory_order_relaxed);
        const unsigned end = head.load(std::memory_order_acquire);
        if (at == end && dropped.load(std::memory_order_relaxed) == 0) return;
        FILE *f = fopen(path.c_str(), "a");
        if (!f) return;
        // Each line goes out in one write, so that two instances do not split each other's lines.
        setvbuf(f, nullptr, _IOLBF, BUFSIZ);
        for (; at != end; ++at) {
            fprintf(f, "%s\n", slot[at % Lines]);
            tail.store(at + 1, std::memory_order_release);
        }
        // A gap at the end of the queue. With newer lines queued, line() puts the notice there.
        if (head.load(std::memory_order_acquire) == end)
            if (const unsigned lost = dropped.exchange(0, std::memory_order_relaxed))
                fprintf(f, "%u lines dropped\n", lost);
        fclose(f);
    }

private:
    void run() {
        // Not at a real-time priority, whatever the thread that started this one runs at.
        const sched_param normal {};
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &normal);
        std::unique_lock<std::mutex> lock(mutex);
        // Woken by time, not by line(), which must not make system calls.
        bool last = false;
        while (!last) {
            last = wake.wait_for(lock, std::chrono::milliseconds(100), [this] { return stopping; });
            lock.unlock();  // so that stop() never waits for the lock behind a slow write
            flush();
            lock.lock();
        }
    }

    const std::string path;
    char slot[Lines][kLogLine] {};
    std::atomic<unsigned> head {0}, tail {0}, dropped {0};  // head and tail only ever count up
    std::thread writer;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;  // guarded by mutex
};

} // namespace pacmidi
