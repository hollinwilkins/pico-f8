// Tests for the .pf8 cart library (sdk/src/pf8cart.c): writing a cart and
// reading it back, and every reason a cart is refused
// (docs/planning/milestone3.md, section 4.7).
#include <stdio.h>
#include <string.h>

#include "pf8cart.h"

static int failures;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            failures++;                                                      \
        }                                                                    \
    } while (0)

// Expect the check to refuse the cart with exactly this message.
#define REFUSED(got, want)                                                                     \
    do {                                                                                       \
        const char *g_ = (got);                                                                \
        if (!g_ || strcmp(g_, (want))) {                                                       \
            printf("  FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, g_ ? g_ : "(accepted)", (want)); \
            failures++;                                                                        \
        }                                                                                      \
    } while (0)

static uint8_t code[64], gfx[8192], extra[5] = {1, 2, 3, 4, 5};
static uint8_t cart[PF8CART_MAX_SIZE + 8];
static size_t n;

static void put_u32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

// A good cart: code at 0x100 with its entry inside, BSS after it, and assets.
static void make_good(void)
{
    for (int i = 0; i < 64; i++) code[i] = (uint8_t)i;
    for (int i = 0; i < 8192; i++) gfx[i] = (uint8_t)(i * 7);
    pf8cart_input s[] = {
        {PF8CART_CODE, 0x100, sizeof code, code},
        {PF8CART_BSS, 0x140, 0x200, NULL},
        {PF8CART_GFX, 0, sizeof gfx, gfx},
        {PF8CART_EXTRA, 0, sizeof extra, extra},   // 5 bytes: the next would be unaligned
        {PF8CART_META, 0, 4, (const uint8_t *)"test"},
    };
    n = pf8cart_write(cart, sizeof cart, 0x104, s, 5);
}

// After changing a cart by hand, make its checksum right again, so that the
// check finds the change itself and not the checksum.
static void fix_crc(void) { put_u32(cart + 16, pf8cart_crc32(cart + PF8CART_HEADER_SIZE, n - PF8CART_HEADER_SIZE)); }

static uint8_t *entry(int i) { return cart + PF8CART_HEADER_SIZE + PF8CART_ENTRY_SIZE * i; }

static void test_crc(void)
{
    // The standard check value for CRC-32.
    CHECK(pf8cart_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    CHECK(pf8cart_crc32(NULL, 0) == 0);
}

static void test_round_trip(void)
{
    make_good();
    CHECK(n > 0 && n % 4 == 0);
    CHECK(pf8cart_check(cart, n) == NULL);
    CHECK(pf8cart_check_loadable(cart, n) == NULL);
    CHECK(pf8cart_entry(cart) == 0x104);
    CHECK(pf8cart_section_count(cart) == 5);
    uint32_t size = 0;
    const uint8_t *p = pf8cart_find(cart, PF8CART_GFX, &size);
    CHECK(p && size == sizeof gfx && !memcmp(p, gfx, size));
    p = pf8cart_find(cart, PF8CART_CODE, &size);
    CHECK(p && size == sizeof code && !memcmp(p, code, size));
    p = pf8cart_find(cart, PF8CART_EXTRA, &size);
    CHECK(p && size == 5 && !memcmp(p, extra, 5));
    p = pf8cart_find(cart, PF8CART_META, &size);
    CHECK(p && size == 4 && !memcmp(p, "test", 4));
    CHECK(pf8cart_find(cart, PF8CART_MAP, &size) == NULL);
    CHECK(pf8cart_find(cart, PF8CART_BSS, &size) == NULL);   // no data to find
    pf8cart_section b = pf8cart_section_at(cart, 1);
    CHECK(b.type == PF8CART_BSS && b.load_addr == 0x140 && b.size == 0x200 && b.offset == 0);
    for (uint32_t i = 0; i < 5; i++) CHECK(pf8cart_section_at(cart, i).offset % 4 == 0);
    CHECK(pf8cart_write(cart, 100, 0, NULL, 0) == PF8CART_HEADER_SIZE);       // an empty cart fits
    CHECK(pf8cart_check(cart, PF8CART_HEADER_SIZE) == NULL);
    make_good();
    CHECK(pf8cart_write(cart, n - 4, 0x104, NULL, 0) != 0);                    // too small a buffer...
    pf8cart_input big = {PF8CART_GFX, 0, sizeof gfx, gfx};
    CHECK(pf8cart_write(cart, 1000, 0, &big, 1) == 0);                         // ...is refused
}

static void test_refusals(void)
{
    make_good();
    REFUSED(pf8cart_check(cart, 31), "too short for a header");
    make_good(); cart[0] = 'X'; fix_crc();
    REFUSED(pf8cart_check(cart, n), "not a .pf8 cart (bad magic)");
    make_good(); cart[4] = 2;
    REFUSED(pf8cart_check(cart, n), "unknown version");
    make_good();
    REFUSED(pf8cart_check(cart, n - 4), "total size does not match the file");
    make_good(); cart[200] ^= 1;
    REFUSED(pf8cart_check(cart, n), "bad checksum");
    make_good(); cart[16] ^= 1;
    REFUSED(pf8cart_check(cart, n), "bad checksum");
    make_good(); put_u32(cart + 20, PF8CART_MAX_SIZE + 4);
    REFUSED(pf8cart_check(cart, PF8CART_MAX_SIZE + 4), "bigger than the cart buffer (128 KB)");
    make_good(); put_u32(cart + 12, 100000); fix_crc();
    REFUSED(pf8cart_check(cart, n), "section table runs past the end");
    make_good(); put_u32(entry(2) + 8, 9000); fix_crc();
    REFUSED(pf8cart_check(cart, n), "a section runs past the end");
    make_good(); put_u32(entry(2) + 12, 0xFFFFFFF0u); fix_crc();
    REFUSED(pf8cart_check(cart, n), "a section runs past the end");
    make_good(); put_u32(entry(2) + 12, pf8cart_section_at(cart, 2).offset + 2); fix_crc();
    REFUSED(pf8cart_check(cart, n), "a section does not start on a 4-byte boundary");
    make_good(); put_u32(entry(1) + 12, 8); fix_crc();
    REFUSED(pf8cart_check(cart, n), "a BSS section has data");
}

static void test_loader_refusals(void)
{
    // An assets-only cart (the desktop's) is a good cart, but not loadable.
    pf8cart_input assets = {PF8CART_GFX, 0, sizeof gfx, gfx};
    n = pf8cart_write(cart, sizeof cart, 0, &assets, 1);
    CHECK(pf8cart_check(cart, n) == NULL);
    REFUSED(pf8cart_check_loadable(cart, n), "no code section");

    pf8cart_input two[] = {{PF8CART_CODE, 0, 64, code}, {PF8CART_CODE, 0x40, 64, code}};
    n = pf8cart_write(cart, sizeof cart, 0, two, 2);
    REFUSED(pf8cart_check_loadable(cart, n), "more than one code section");

    pf8cart_input bss2[] = {{PF8CART_CODE, 0, 64, code}, {PF8CART_BSS, 64, 4, NULL}, {PF8CART_BSS, 68, 4, NULL}};
    n = pf8cart_write(cart, sizeof cart, 0, bss2, 3);
    REFUSED(pf8cart_check_loadable(cart, n), "more than one BSS section");

    pf8cart_input high[] = {{PF8CART_CODE, PF8CART_RAM_SIZE - 32, 64, code}};
    n = pf8cart_write(cart, sizeof cart, PF8CART_RAM_SIZE - 32, high, 1);
    REFUSED(pf8cart_check_loadable(cart, n), "code does not fit in program RAM");

    pf8cart_input wrap[] = {{PF8CART_CODE, 0xFFFFFFF0u, 64, code}};
    n = pf8cart_write(cart, sizeof cart, 0xFFFFFFF0u, wrap, 1);
    REFUSED(pf8cart_check_loadable(cart, n), "code does not fit in program RAM");

    pf8cart_input bss_big[] = {{PF8CART_CODE, 0, 64, code}, {PF8CART_BSS, 64, PF8CART_RAM_SIZE, NULL}};
    n = pf8cart_write(cart, sizeof cart, 0, bss_big, 2);
    REFUSED(pf8cart_check_loadable(cart, n), "BSS does not fit in program RAM");

    pf8cart_input odd[] = {{PF8CART_CODE, 2, 64, code}};
    n = pf8cart_write(cart, sizeof cart, 2, odd, 1);
    REFUSED(pf8cart_check_loadable(cart, n), "code or BSS not on a 4-byte boundary");

    pf8cart_input one[] = {{PF8CART_CODE, 0x100, 64, code}};
    n = pf8cart_write(cart, sizeof cart, 0x100 + 64, one, 1);
    REFUSED(pf8cart_check_loadable(cart, n), "the entry point is outside the code");
    n = pf8cart_write(cart, sizeof cart, 0xFC, one, 1);
    REFUSED(pf8cart_check_loadable(cart, n), "the entry point is outside the code");
    n = pf8cart_write(cart, sizeof cart, 0x100 + 60, one, 1);
    CHECK(pf8cart_check_loadable(cart, n) == NULL);

    // A loadable cart must still be a good cart.
    make_good(); cart[200] ^= 1;
    REFUSED(pf8cart_check_loadable(cart, n), "bad checksum");
}

int main(void)
{
    test_crc();
    test_round_trip();
    test_refusals();
    test_loader_refusals();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("cart tests passed\n");
    return 0;
}
