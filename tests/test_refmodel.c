// Tests for the GPU reference model: one or more per command, checking
// exact pixels, including the behaviour choices R1-U1 to R1-U8
// (docs/research/r1-pico8-behaviour.md, section 9).
#include <stdio.h>
#include <string.h>

#include "pf8g_cmd.h"
#include "pf8ref.h"

static int failures;
static pf8ref g;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void w(uint32_t word) { pf8ref_write(&g, word); }
static void cmd0(int op, uint32_t flags) { w(PF8G_CMD_HEADER(op, 0, flags)); }
static void cls(int c) { cmd0(PF8G_OP_CLS, (uint32_t)c); }

static void set_color(int c) { cmd0(PF8G_OP_SET_COLOR, (uint32_t)c); }

// Sets the colour, then draws: shapes take no colour of their own.
static void rect(int op, int x0, int y0, int x1, int y1, int col)
{
    set_color(col);
    w(PF8G_CMD_HEADER(op, 2, 0));
    w(PF8G_CMD_XY(x0, y0));
    w(PF8G_CMD_XY(x1, y1));
}

static void spr(int n, int sw, int sh, int x, int y, int flags)
{
    w(PF8G_CMD_HEADER(PF8G_OP_SPR, 2, (uint32_t)flags));
    w((uint32_t)n | ((uint32_t)sw << 8) | ((uint32_t)sh << 16));
    w(PF8G_CMD_XY(x, y));
}

static void vram_write(int addr, const uint8_t *bytes, int len)
{
    int words = (len + 3) / 4;
    w(PF8G_CMD_HEADER(PF8G_OP_VRAM_WRITE, 2 + words, 0));
    w((uint32_t)addr);
    w((uint32_t)len);
    for (int i = 0; i < words; i++) {
        uint32_t v = 0;
        for (int b = 0; b < 4 && i * 4 + b < len; b++) v |= (uint32_t)bytes[i * 4 + b] << (8 * b);
        w(v);
    }
}

// Set pixel (x, y) of the sprite sheet directly.
static void sheet_pixel(int x, int y, int c)
{
    uint8_t *b = &g.vram[PF8G_SPRITE_BASE + y * 64 + x / 2];
    *b = (x & 1) ? (uint8_t)((*b & 0x0F) | (c << 4)) : (uint8_t)((*b & 0xF0) | c);
}

static int count(int c)
{
    int n = 0;
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) n += pf8ref_pget(&g, x, y) == c;
    return n;
}

static void fresh(void)
{
    pf8ref_init(&g);
    cls(0);
}

static void test_cls(void)
{
    fresh();
    cls(12);
    CHECK(count(12) == 128 * 128);
    // Low nibble is the left pixel.
    rect(PF8G_OP_RECTFILL, 0, 0, 0, 0, 7);
    CHECK(g.vram[PF8G_SCREEN_BASE] == 0xC7);
}

static void test_rect(void)
{
    fresh();
    rect(PF8G_OP_RECTFILL, 0, 0, 1, 1, 8);  // R1-U1: corners inclusive
    CHECK(count(8) == 4);
    fresh();
    rect(PF8G_OP_RECTFILL, 5, 6, 2, 3, 8);  // R1-U2: reversed corners
    CHECK(count(8) == 16 && pf8ref_pget(&g, 2, 3) == 8 && pf8ref_pget(&g, 5, 6) == 8);
    fresh();
    rect(PF8G_OP_RECT, 10, 10, 14, 13, 9);  // outline only
    CHECK(count(9) == 5 * 2 + 2 * 2);
    CHECK(pf8ref_pget(&g, 12, 11) == 0);
    fresh();
    rect(PF8G_OP_RECTFILL, -5, -5, 2, 130, 3);  // R1-U8: off-screen dropped
    CHECK(count(3) == 3 * 128);
}

static void test_colour(void)
{
    fresh();
    // Draws a one-pixel RECTFILL with no colour of its own.
    w(PF8G_CMD_HEADER(PF8G_OP_RECTFILL, 2, 0));
    w(PF8G_CMD_XY(0, 0));
    w(PF8G_CMD_XY(0, 0));
    CHECK(pf8ref_pget(&g, 0, 0) == 6);  // R1-U4: starts at 6
    set_color(11);
    w(PF8G_CMD_HEADER(PF8G_OP_RECTFILL, 2, 0));
    w(PF8G_CMD_XY(2, 0));
    w(PF8G_CMD_XY(2, 0));
    CHECK(pf8ref_pget(&g, 2, 0) == 11);
    cls(4);  // CLS clears in its own colour and leaves the current one alone
    CHECK(g.pen == 11);
}

static void test_camera(void)
{
    fresh();
    w(PF8G_CMD_HEADER(PF8G_OP_CAMERA, 1, 0));
    w(PF8G_CMD_XY(10, -5));
    rect(PF8G_OP_RECTFILL, 10, -5, 10, -5, 7);
    CHECK(pf8ref_pget(&g, 0, 0) == 7 && count(7) == 1);
}

static void test_palettes(void)
{
    fresh();
    cmd0(PF8G_OP_PAL, 8 | (2 << 4));  // draw palette: 8 -> 2
    rect(PF8G_OP_RECTFILL, 0, 0, 0, 0, 8);
    CHECK(pf8ref_pget(&g, 0, 0) == 2);
    cmd0(PF8G_OP_PAL_RESET, 0);
    rect(PF8G_OP_RECTFILL, 1, 0, 1, 0, 8);
    CHECK(pf8ref_pget(&g, 1, 0) == 8);

    // The screen palette changes what is shown, not what is drawn.
    cmd0(PF8G_OP_PAL, 8 | (12 << 4) | 0x100);
    cmd0(PF8G_OP_FLIP, 0);
    static uint8_t frame[128 * 128];
    pf8ref_frame(&g, frame);
    CHECK(pf8ref_pget(&g, 1, 0) == 8 && frame[1] == 12 && frame[0] == 2);
    CHECK(g.flips == 1);
}

static void test_sprites(void)
{
    fresh();
    // Sprite 17 is at sheet (8, 8) (R1-U7). Put colour 5 at its top-left,
    // colour 9 at its top-right and colour 0 (transparent) elsewhere.
    sheet_pixel(8, 8, 5);
    sheet_pixel(15, 8, 9);
    cls(1);
    spr(17, 1, 1, 20, 30, 0);
    CHECK(pf8ref_pget(&g, 20, 30) == 5 && pf8ref_pget(&g, 27, 30) == 9);
    CHECK(pf8ref_pget(&g, 21, 31) == 1);  // colour 0 is transparent by default
    CHECK(count(1) == 128 * 128 - 2);

    cls(1);
    spr(17, 1, 1, 20, 30, 1);  // flip x
    CHECK(pf8ref_pget(&g, 27, 30) == 5 && pf8ref_pget(&g, 20, 30) == 9);
    cls(1);
    spr(17, 1, 1, 20, 30, 2);  // flip y
    CHECK(pf8ref_pget(&g, 20, 37) == 5);

    // R1-U5: palt mask bit 15 - i is colour i. Make 5 transparent, 0 opaque.
    cls(1);
    cmd0(PF8G_OP_PALT, 0x8000u >> 5);
    spr(17, 1, 1, 20, 30, 0);
    CHECK(pf8ref_pget(&g, 20, 30) == 1 && pf8ref_pget(&g, 21, 31) == 0);
    cmd0(PF8G_OP_PAL_RESET, 0);

    // A 2x1 block draws sprites 16 and 17 side by side.
    cls(1);
    sheet_pixel(0, 8, 4);  // sprite 16's top-left
    spr(16, 2, 1, 0, 0, 0);
    CHECK(pf8ref_pget(&g, 0, 0) == 4 && pf8ref_pget(&g, 8, 0) == 5 && pf8ref_pget(&g, 15, 0) == 9);
}

static void test_map(void)
{
    fresh();
    sheet_pixel(8, 0, 6);   // sprite 1 top-left = 6
    sheet_pixel(16, 0, 7);  // sprite 2 top-left = 7
    uint8_t cells[3] = {1, 0, 2};  // row 0: sprite 1, empty, sprite 2
    vram_write(PF8G_MAP_BASE, cells, 3);
    uint8_t flags[3] = {0, 0x01, 0x02};  // sprite 1 flag 0, sprite 2 flag 1
    vram_write(PF8G_FLAGS_BASE, flags, 3);

    w(PF8G_CMD_HEADER(PF8G_OP_MAP, 3, 0));
    w(PF8G_CMD_XY(0, 0));
    w(PF8G_CMD_XY(3, 1));
    w(PF8G_CMD_XY(4, 2));
    CHECK(pf8ref_pget(&g, 4, 2) == 6 && pf8ref_pget(&g, 20, 2) == 7);
    CHECK(count(6) == 1 && count(7) == 1);  // the empty cell drew nothing

    cls(0);  // keep the map and flags in VRAM
    w(PF8G_CMD_HEADER(PF8G_OP_MAP, 3, 0x02));  // only sprites with flag 1
    w(PF8G_CMD_XY(0, 0));
    w(PF8G_CMD_XY(3, 1));
    w(PF8G_CMD_XY(0, 0));
    CHECK(count(6) == 0 && count(7) == 1);
}

static void test_glyph(void)
{
    fresh();
    // Character 'a' (97): rows 0 and 2 of a test glyph.
    uint8_t glyph[8] = {0x05, 0x00, 0x02};  // bits 0 and 2, then bit 1
    vram_write(PF8G_FONT_BASE + 8 * 97, glyph, 8);
    set_color(10);
    w(PF8G_CMD_HEADER(PF8G_OP_GLYPH, 2, 0));
    w(97);
    w(PF8G_CMD_XY(50, 60));
    CHECK(pf8ref_pget(&g, 50, 60) == 10 && pf8ref_pget(&g, 51, 60) == 0 && pf8ref_pget(&g, 52, 60) == 10);
    CHECK(pf8ref_pget(&g, 51, 62) == 10 && count(10) == 3);
}

static void test_vram(void)
{
    fresh();
    uint8_t data[7] = {1, 2, 3, 4, 5, 6, 7};
    vram_write(0x8000, data, 7);
    CHECK(!memcmp(&g.vram[0x8000], data, 7) && g.vram[0x8007] == 0);
    w(PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0));
    w(0x8001);
    w(6);
    uint32_t a = 0, b = 0, c = 0;
    CHECK(pf8ref_read(&g, &a) && pf8ref_read(&g, &b) && !pf8ref_read(&g, &c));
    CHECK(a == 0x05040302u && b == 0x0706u);

    // The longest read allowed fills the read-back port; one byte more is
    // an error that sends nothing.
    w(PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0));
    w(0);
    w(PF8G_VRAM_READ_MAX + 1);
    CHECK(g.errors == 1 && !pf8ref_read(&g, &a));
    w(PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0));
    w(0);
    w(PF8G_VRAM_READ_MAX);
    CHECK(g.errors == 1 && g.rb_count == PF8REF_READBACK_WORDS);
}

static void test_errors(void)
{
    fresh();
    w(PF8G_CMD_HEADER(0x7F, 0, 0));        // unknown opcode
    w(PF8G_CMD_HEADER(PF8G_OP_CLS, 1, 3));  // wrong argument count
    w(0);
    CHECK(g.errors == 2);
    cls(3);  // the stream is still in step afterwards
    CHECK(count(3) == 128 * 128);
}

int main(void)
{
    struct { const char *name; void (*fn)(void); } tests[] = {
        {"cls", test_cls},         {"rect", test_rect},         {"colour", test_colour},
        {"camera", test_camera},   {"palettes", test_palettes}, {"sprites", test_sprites},
        {"map", test_map},         {"glyph", test_glyph},       {"vram", test_vram},
        {"errors", test_errors},
    };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        int before = failures;
        tests[i].fn();
        printf("%s %s\n", failures == before ? "ok  " : "FAIL", tests[i].name);
    }
    return failures ? 1 : 0;
}
