// console_ram: loads and stores of every size and alignment, at both ends of
// program RAM. Linked with its stack moved down to 0x1F000 (CMakeLists.txt),
// so the top 4 KB of RAM is free to test.
#include "check.h"

extern char _end[];          // end of the program's .bss
static uint32_t zeros[64];   // .bss: the loader cleared RAM

static void test_region(volatile uint8_t *p, const char *name)
{
    volatile uint16_t *h = (volatile uint16_t *)p;
    volatile uint32_t *w = (volatile uint32_t *)p;

    // Bytes: write 16 distinct ones, read them back as bytes, halves and words.
    for (int i = 0; i < 16; i++) p[i] = (uint8_t)(0x10 + i * 0x11);
    for (int i = 0; i < 16; i++) CHECK_EQ(name, p[i], (uint8_t)(0x10 + i * 0x11));
    CHECK_EQ(name, h[0], 0x2110);
    CHECK_EQ(name, w[1], 0x87766554);

    // Halfwords and words written over them; neighbours must not change.
    h[1] = 0xBEEF;
    CHECK_EQ(name, w[0], 0xBEEF2110);
    w[2] = 0xCAFEF00D;
    CHECK_EQ(name, p[7], 0x87);
    CHECK_EQ(name, p[8], 0x0D);
    CHECK_EQ(name, p[12], 0xDC);

    // Misaligned halfwords and words: the core splits them into two bus
    // requests. Every offset from 1 to 3.
    for (int off = 1; off < 4; off++) {
        volatile uint32_t *mw = (volatile uint32_t *)(p + 16 + off);
        volatile uint16_t *mh = (volatile uint16_t *)(p + 32 + off);
        *mw = 0x11223344u * (uint32_t)off;
        *mh = (uint16_t)(0xA1B2u + off);
        CHECK_EQ(name, *mw, 0x11223344u * (uint32_t)off);
        CHECK_EQ(name, *mh, (uint16_t)(0xA1B2u + off));
        CHECK_EQ(name, p[16 + off], (uint8_t)(0x44u * off));   // little-endian
    }

    // Signed loads extend the sign bit.
    p[40] = 0x80;
    h[21] = 0x8001;
    CHECK_EQ(name, (int32_t)(int8_t)p[40], -128);
    CHECK_EQ(name, (int32_t)(int16_t)h[21], -32767);
}

int main(void)
{
    for (int i = 0; i < 64; i++) CHECK_EQ(".bss starts zero", zeros[i], 0);
    // Above the program, RAM is untouched: also zero.
    volatile uint32_t *free_ram = (volatile uint32_t *)(((uintptr_t)_end + 63) & ~63u);
    for (int i = 0; i < 256; i++) CHECK_EQ("free RAM starts zero", free_ram[i], 0);

    test_region((volatile uint8_t *)free_ram, "low");
    test_region((volatile uint8_t *)0x1FFC0, "top");   // last 64 bytes of RAM
    // The very last word.
    *(volatile uint32_t *)0x1FFFC = 0x5A5AA5A5;
    CHECK_EQ("last word", *(volatile uint32_t *)0x1FFFC, 0x5A5AA5A5);

    // Address lines: a marker in the last word must not show up at any
    // address that differs from it in one address bit. If an address wire
    // were stuck or missing, two of these would be the same word. Only
    // reads, so the stack and the program below are left alone.
    for (int bit = 2; bit < 17; bit++)
        CHECK_EQ("address line", *(volatile uint32_t *)(0x1FFFCu ^ (1u << bit)) == 0x5A5AA5A5, 0);
    return failures;
}
