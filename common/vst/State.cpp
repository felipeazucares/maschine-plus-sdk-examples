// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#include "State.h"

#include "base/source/fstreamer.h"

#include <algorithm>
#include <cmath>

namespace lab::vst {

using Steinberg::IBStreamer;

namespace {

// More entries than any plug-in has parameters: the stream is not a state, and the count must
// not drive a long loop.
constexpr uint32_t kMaxEntries = 4096;

} // namespace

bool writeState(Steinberg::IBStream *stream, uint32_t magic, uint32_t version, std::span<const double> values)
{
    if (!stream)
        return false;
    IBStreamer streamer(stream, kLittleEndian);
    if (!streamer.writeInt32u(magic) || !streamer.writeInt32u(version)
        || !streamer.writeInt32u(static_cast<uint32_t>(values.size())))
        return false;
    for (uint32_t id = 0; id < values.size(); ++id)
        if (!streamer.writeInt32u(id) || !streamer.writeDouble(values[id]))
            return false;
    return true;
}

bool readState(Steinberg::IBStream *stream, uint32_t magic, uint32_t &version, std::span<double> values)
{
    if (!stream)
        return false;
    IBStreamer streamer(stream, kLittleEndian);
    Steinberg::uint32 fileMagic = 0, fileVersion = 0, count = 0;
    if (!streamer.readInt32u(fileMagic) || fileMagic != magic || !streamer.readInt32u(fileVersion)
        || !streamer.readInt32u(count) || count > kMaxEntries)
        return false;
    for (uint32_t i = 0; i < count; ++i) {
        Steinberg::uint32 id = 0;
        double value = 0.0;
        if (!streamer.readInt32u(id) || !streamer.readDouble(value))
            return false;
        if (id < values.size() && std::isfinite(value))
            values[id] = std::clamp(value, 0.0, 1.0);
    }
    version = fileVersion;
    return true;
}

} // namespace lab::vst
