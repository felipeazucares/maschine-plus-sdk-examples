// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace lab::dsp {

/// Makes the CPU treat denormal floats as zero while the object lives, and restores the mode
/// after. A filter or delay that decays towards zero reaches denormal numbers, and arithmetic on
/// them is many times slower on x86, which shows as a CPU spike in the silence after a note.
/// Create one at the top of process(). The mode belongs to the thread, and code of the host
/// may depend on the mode that the host set.
class ScopedFlushDenormals
{
public:
#if defined(__SSE__)
    ScopedFlushDenormals() : saved_(_mm_getcsr())
    {
        // Bit 15: flush-to-zero for results. Bit 6: denormals-are-zero for operands.
        _mm_setcsr(saved_ | 0x8040);
    }
    ~ScopedFlushDenormals() { _mm_setcsr(saved_); }

private:
    unsigned saved_;
#else
    ScopedFlushDenormals() {}
#endif
    ScopedFlushDenormals(const ScopedFlushDenormals &) = delete;
    ScopedFlushDenormals &operator=(const ScopedFlushDenormals &) = delete;
};

} // namespace lab::dsp
