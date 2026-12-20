// console_regs: the registers of P1 (SEED, CYCLES, DEBUG_CHAR, EXIT,
// BAD_ACCESS) and bad accesses. Run with -s 0x1234abcd and -b 8: the bench
// expects exactly the 8 bad accesses made below.
#include "check.h"

#define AT(a) (*(volatile uint32_t *)(a))

int main(void)
{
    CHECK_EQ("SEED", PF8_SEED, 0x1234abcd);

    uint32_t c0 = PF8_CYCLES, c1 = PF8_CYCLES;
    CHECK_EQ("CYCLES moves", c1 > c0, 1);
    CHECK_EQ("CYCLES gap", c1 - c0 < 20, 1);

    put_str("hello from the console\n");

    // Bad accesses: each is counted, reads give 0, writes do nothing.
    CHECK_EQ("bad accesses before", PF8_BAD_ACCESS, 0);
    CHECK_EQ("read past program RAM", AT(0x00020000), 0);      // 1
    AT(0x00020000) = 1;                                        // 2
    CHECK_EQ("read unmapped", AT(0x30000000), 0);              // 3
    AT(0x20000000) = 5;                                        // 4: the cart buffer is read-only
    CHECK_EQ("read DEBUG_CHAR", PF8_DEBUG_CHAR, 0);            // 5: write-only
    PF8_SEED = 7;                                              // 6: read-only
    CHECK_EQ("SEED unchanged", PF8_SEED, 0x1234abcd);
    CHECK_EQ("read unused register", PF8_REG(0x30), 0);        // 7
    PF8_REG(0x3C) = 1;                                         // 8
    CHECK_EQ("bad accesses after", PF8_BAD_ACCESS, 8);
    return failures;
}
