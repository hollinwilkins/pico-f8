// Helpers for the console's test programs: debug text and checks.
// A test's main returns the number of failed checks; crt0.S writes it to EXIT.
#ifndef CHECK_H
#define CHECK_H

#include <stdint.h>

#include "pf8_console.h"

static int failures;

__attribute__((unused)) static void put_str(const char *s)
{
    while (*s) PF8_DEBUG_CHAR = (uint8_t)*s++;
}

__attribute__((unused)) static void put_hex(uint32_t v)
{
    for (int i = 28; i >= 0; i -= 4) PF8_DEBUG_CHAR = "0123456789abcdef"[(v >> i) & 15];
}

// CHECK_EQ(what, got, want): prints and counts a failure if they differ.
#define CHECK_EQ(what, got, want) check_eq((what), (uint32_t)(got), (uint32_t)(want))
__attribute__((unused)) static void check_eq(const char *what, uint32_t got, uint32_t want)
{
    if (got == want) return;
    failures++;
    put_str("FAIL ");
    put_str(what);
    put_str(": got ");
    put_hex(got);
    put_str(", want ");
    put_hex(want);
    put_str("\n");
}

#endif
