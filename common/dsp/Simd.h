// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

namespace lab::dsp {

/// Four floats in one SIMD register, as a vector type of the GCC and Clang vector extension. The
/// arithmetic operators work on all four lanes, and a scalar operand applies to each lane. The
/// type needs no intrinsics, so the same code builds for x86-64 and ARM64.
using Float4 = float __attribute__((vector_size(16)));

} // namespace lab::dsp
