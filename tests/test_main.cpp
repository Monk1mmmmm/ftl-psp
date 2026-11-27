// Minimal dependency-free test runner.
#include <stdio.h>

#include "core/rng.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (cond) ++g_pass;                                               \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static void testPcgReference() {
    // Reference values from pcg32-demo with srandom(42, 54).
    core::Rng r(42, 54);
    const uint32_t expect[] = {0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e};
    for (uint32_t e : expect) CHECK(r.next() == e);
}

static void testRange() {
    core::Rng r(1, 1);
    for (int i = 0; i < 10000; ++i) {
        int v = r.range(-3, 5);
        CHECK(v >= -3 && v <= 5);
    }
    CHECK(r.below(1) == 0);
}

int main() {
    testPcgReference();
    testRange();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
