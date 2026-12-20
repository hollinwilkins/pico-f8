// console_cart: the program reads its own cart from the cart buffer
// (docs/planning/milestone3.md, section 4.7). The bench loaded it there from
// cart.pf8, built with --title "cart test" and an EXTRA section of 7000
// numbered lines ("line 00000\n" to "line 06999\n"), which makes the cart
// over 64 KB. Run with -b 1: one write to the read-only cart buffer.
#include "check.h"
#include "pf8cart.h"

extern char _start[];

static int same(const uint8_t *a, const char *b, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (a[i] != (uint8_t)b[i]) return 0;
    return 1;
}

enum { LINES = 7000, LINE = 11 };

// Does p hold "line NNNNN\n" for line i?
static int line_ok(const uint8_t *p, uint32_t i)
{
    if (!same(p, "line ", 5) || p[10] != '\n') return 0;
    for (int d = 9; d >= 5; d--, i /= 10)
        if (p[d] != '0' + i % 10) return 0;
    return 1;
}

int main(void)
{
    const uint8_t *cart = (const uint8_t *)PF8_CART_BASE;
    volatile const uint8_t *vb = cart;
    volatile const uint16_t *vh = (volatile const uint16_t *)cart;

    // Byte, halfword and word reads of the cart buffer.
    CHECK_EQ("magic as a word", *(volatile const uint32_t *)cart, 0x00384650);   // "PF8\0"
    CHECK_EQ("magic byte 1", vb[1], 'F');
    CHECK_EQ("magic byte 2", vb[2], '8');
    CHECK_EQ("magic high half", vh[1], 0x0038);

    // The whole cart checks out on the core: the same code the loader runs.
    // (One check: the checksum of this 81 KB cart takes about 1.5 million
    // cycles here.)
    uint32_t size = pf8cart_u32(cart + 20);
    const char *err = pf8cart_check_loadable(cart, size);
    if (err) {
        put_str("FAIL cart refused: ");
        put_str(err);
        put_str("\n");
        failures++;
    }
    CHECK_EQ("entry is _start", pf8cart_entry(cart), (uint32_t)_start);

    uint32_t n = 0;
    const uint8_t *p = pf8cart_find(cart, PF8CART_EXTRA, &n);
    CHECK_EQ("EXTRA found", p != 0, 1);
    CHECK_EQ("EXTRA size", n, LINES * LINE);
    uint32_t bad = 0;
    for (uint32_t i = 0; p && i < LINES; i++) bad += !line_ok(p + LINE * i, i);
    CHECK_EQ("EXTRA lines wrong", bad, 0);
    CHECK_EQ("cart reaches past 64 KB", p && p + n > cart + 0x10000, 1);
    p = pf8cart_find(cart, PF8CART_META, &n);
    CHECK_EQ("META size", n, 9);
    CHECK_EQ("META bytes", p && same(p, "cart test", 9), 1);
    CHECK_EQ("no GFX", pf8cart_find(cart, PF8CART_GFX, &n) == 0, 1);

    // The CODE section is this program: its first word is the one at _start.
    p = pf8cart_find(cart, PF8CART_CODE, &n);
    CHECK_EQ("CODE's first word", p ? pf8cart_u32(p) : 0, *(volatile uint32_t *)_start);

    // The cart buffer is read-only: a write is a bad access and changes nothing.
    volatile uint32_t *w = (volatile uint32_t *)(PF8_CART_BASE + 64);
    uint32_t before = *w;
    *w = ~before;
    CHECK_EQ("one bad access", PF8_BAD_ACCESS, 1);
    CHECK_EQ("cart unchanged", *w, before);
    return failures;
}
