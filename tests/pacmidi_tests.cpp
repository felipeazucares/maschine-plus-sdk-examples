// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Tests of Pac-Midi's mapping. Same style as common_tests: a failed CHECK prints its line, and
// the exit status is the number of failures.

#include "PacMidiMap.h"

#include <cstdio>

namespace {

int failures = 0;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (false)

using namespace pacmidi;

void testStep()
{
    // Every choice index survives the trip through its normalized value.
    for (unsigned id = 0; id < kParamCount; ++id)
        for (int i = 0; i < kChoices[id]; ++i)
            CHECK(step(normal(i, kChoices[id]), kChoices[id]) == i);
    // Out-of-range values from a host are limited.
    CHECK(step(-0.5, 16) == 0);
    CHECK(step(1.0, 16) == 15);
    CHECK(step(7.0, 16) == 15);
}

void testMessages()
{
    Message m[3];
    // Bank 1 (CC#0 = 0) on channel 1, LSB off: Bank Select, then the program.
    int n = messagesFor(0, 1, 0, 42, m);
    CHECK(n == 2);
    CHECK(m[0].kind == Message::Controller && m[0].number == 0 && m[0].value == 0 && m[0].channel == 0);
    CHECK(m[1].kind == Message::ProgramChange && m[1].value == 42 && m[1].channel == 0);

    // MiniFreak bank 4 is CC#0 = 3: choice index 4.
    n = messagesFor(9, 4, 0, 127, m);
    CHECK(n == 2 && m[0].value == 3 && m[0].channel == 9 && m[1].value == 127);

    // Both bank bytes: MSB first, then LSB, then the program.
    n = messagesFor(2, 6, 11, 5, m);
    CHECK(n == 3);
    CHECK(m[0].number == 0 && m[0].value == 5);
    CHECK(m[1].number == 32 && m[1].value == 10);
    CHECK(m[2].kind == Message::ProgramChange && m[2].value == 5);

    // Bank Off and LSB Off: the program alone.
    n = messagesFor(0, 0, 0, 0, m);
    CHECK(n == 1 && m[0].kind == Message::ProgramChange && m[0].value == 0);

    // LSB without a bank: only the LSB and the program.
    n = messagesFor(0, 0, 3, 1, m);
    CHECK(n == 2 && m[0].number == 32 && m[0].value == 2);
}

} // namespace

int main()
{
    testStep();
    testMessages();
    printf(failures ? "%d CHECK(s) failed\n" : "all tests passed\n", failures);
    return failures;
}
