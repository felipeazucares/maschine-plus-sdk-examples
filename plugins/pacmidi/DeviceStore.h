// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// The devices file (#21): read so that a damaged file never wipes what is known, written so that
// it is on the card before the call returns. Never on the audio thread. No ALSA and no VST3 SDK,
// so that the tests can run on any host.

#pragma once

#include "PacMidiMap.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <string>

namespace pacmidi {

enum class Load { Ok, Missing, Empty };

// Reads one file into `out`, only if it holds something we understand. Empty: it opened, but
// nothing in it was (an interrupted write, or not our file).
inline Load readDevicesFile(const std::string &path, Device (&out)[16])
{
    FILE *f = fopen(path.c_str(), "r");
    if (!f) return Load::Missing;
    Device read[16];
    const int understood = readDevices(f, read);
    fclose(f);
    if (understood == 0) return Load::Empty;
    for (int i = 0; i < 16; ++i) out[i] = read[i];
    return Load::Ok;
}

// The file, or else the backup of the one before. Anything but Ok leaves `out` as it was.
inline Load loadDevicesFile(const std::string &path, Device (&out)[16])
{
    const Load main = readDevicesFile(path, out);
    if (main == Load::Ok) return main;
    if (readDevicesFile(path + ".bak", out) == Load::Ok) return Load::Ok;
    return main;
}

struct SaveResult
{
    bool ok = true;
    const char *step = "";  // what failed
    int err = 0;            // errno
};

inline void syncFolderOf(const std::string &path)
{
    const auto slash = path.rfind('/');
    const std::string dir = slash == std::string::npos ? "." : path.substr(0, slash ? slash : 1);
    const int fd = open(dir.c_str(), O_RDONLY);
    if (fd < 0) return;
    fsync(fd);
    close(fd);
}

// Writes `devices` to `path`: to a temp file of its own (`tag` tells instances apart), flushed to
// the card, then renamed over the file, with the file before it kept as `path.bak`. A power cut
// leaves the old file, the new one or the backup, never half of one.
inline SaveResult writeDevicesFile(const std::string &path, const void *tag, const Device (&devices)[16])
{
    char suffix[40];
    snprintf(suffix, sizeof suffix, ".%p.tmp", tag);
    const std::string temp = path + suffix;
    FILE *f = fopen(temp.c_str(), "w");
    if (!f) return {false, "open", errno};
    const bool written = writeDevices(f, devices);
    const int writeErr = errno;
    const bool synced = written && fsync(fileno(f)) == 0;
    const int syncErr = errno;
    const bool closed = fclose(f) == 0;
    const int closeErr = errno;
    if (!written || !synced || !closed) {
        remove(temp.c_str());
        return {false, !written ? "write" : !synced ? "fsync" : "close",
                !written ? writeErr : !synced ? syncErr : closeErr};
    }
    // Keep the file that is there, but only if it is one worth keeping.
    Device scratch[16];
    if (readDevicesFile(path, scratch) == Load::Ok) rename(path.c_str(), (path + ".bak").c_str());
    if (rename(temp.c_str(), path.c_str()) != 0) {
        const int e = errno;
        remove(temp.c_str());
        return {false, "rename", e};
    }
    syncFolderOf(path);
    return {};
}

// True if `dir` is where a file system is mounted, as the SD card's folder is only once the card
// is. A folder that is not mounted yet is an empty one on the device's own storage: a write to it
// would be hidden by the mount.
inline bool isMountPoint(const std::string &dir)
{
    struct stat a, b;
    if (stat(dir.c_str(), &a) != 0 || stat((dir + "/..").c_str(), &b) != 0) return false;
    return a.st_dev != b.st_dev || a.st_ino == b.st_ino;
}

// Changes the file as a whole, under a lock (`lockPath`, a file of its own, not on the card)
// against other instances: reads the file, lets `change` edit the devices, and writes them if it
// says it did. A file that cannot be read leaves `devices` as they were. `devices` has the change
// even when the write fails, so that the caller can keep it.
template <class Change>
SaveResult updateDevices(const std::string &path, const std::string &lockPath, const void *tag,
                         Device (&devices)[16], Change &&change)
{
    const int lock = open(lockPath.c_str(), O_CREAT | O_RDWR, 0644);
    if (lock >= 0) flock(lock, LOCK_EX);
    loadDevicesFile(path, devices);
    SaveResult result;
    if (change(devices)) result = writeDevicesFile(path, tag, devices);
    if (lock >= 0) {
        flock(lock, LOCK_UN);
        close(lock);
    }
    return result;
}

}  // namespace pacmidi
