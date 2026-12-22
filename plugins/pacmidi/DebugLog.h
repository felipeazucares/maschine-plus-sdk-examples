// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// The debug build's log (#3). process() must not touch the SD card, which can block for a long
// time, so line() only queues the text in memory and a thread of this class writes it out.
#pragma once

#include "Poller.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace pacmidi {

constexpr int kLogLine = 160;  // longest line, with its terminating zero

// A queue of `Lines` lines. line() may be called from several threads (the audio thread, the host
// thread, the file writer): they take turns for the few microseconds that a line takes, which is
// fine in a debug build. The other methods must not be called from the audio thread.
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
        while (busy.test_and_set(std::memory_order_acquire)) {}
        struct Release {
            std::atomic_flag &flag;
            ~Release() { flag.clear(std::memory_order_release); }
        } release {busy};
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
        writer.start([this] { flush(); });
    }

    // Ends the thread, after it has written what is queued.
    void stop() { writer.stop(); }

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
    const std::string path;
    char slot[Lines][kLogLine] {};
    std::atomic<unsigned> head {0}, tail {0}, dropped {0};  // head and tail only ever count up
    std::atomic_flag busy;  // line()'s turn-taking
    Poller writer;  // last, so that it stops before what it reads goes
};

} // namespace pacmidi
