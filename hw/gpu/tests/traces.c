// Writes the GPU's test traces: one file per test, each a list of 32-bit
// little-endian command words, the same format the desktop runtime records
// with --record-trace. The words come from the SDK's own packing code
// (sdk/src/pf8g.c), so the tests send exactly what a game would.
//
//   gpu_traces <out-dir>
//
// The test bench (hw/gpu/tb/gpu_tb.cpp) runs each trace on the simulated
// GPU and the reference model side by side.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pf8_port.h"
#include "pf8g.h"
#include "pf8g_cmd.h"

// ---- the SDK's port: collect words into the current trace file -------------

static FILE *out;

void pf8_port_gpu_write(uint32_t word)
{
    uint8_t b[4] = {(uint8_t)word, (uint8_t)(word >> 8), (uint8_t)(word >> 16), (uint8_t)(word >> 24)};
    fwrite(b, 1, 4, out);
}
uint32_t pf8_port_gpu_read(void) { return 0; }  // traces only send
int pf8_port_buttons(int player) { (void)player; return 0; }
void pf8_port_print(const char *s) { (void)s; }

// A raw command, for words the SDK would never send (malformed commands).
static void raw(uint32_t op, uint32_t count, uint32_t flags, const uint32_t *args)
{
    pf8_port_gpu_write(PF8G_CMD_HEADER(op, count, flags));
    for (uint32_t i = 0; i < count; i++) pf8_port_gpu_write(args ? args[i] : 0x12345678u * (i + 1));
}

// A VRAM_READ without the SDK, which would split a read that is too long.
static void raw_read(uint32_t addr, uint32_t len)
{
    const uint32_t a[2] = {addr, len};
    raw(PF8G_OP_VRAM_READ, 2, 0, a);
}

// ---- P1: RESET, CLS, FLIP and the command reader -------------------------------

// FLIP with nothing drawn: the screen is all zeros.
static void t_flip_empty(void) { pf8g_flip(); }

// Every colour, one frame each.
static void t_cls(void)
{
    for (int c = 0; c < 16; c++) {
        pf8g_cls(c);
        pf8g_flip();
    }
}

// RESET between frames changes no pixels.
static void t_reset(void)
{
    pf8g_cls(9);
    pf8g_reset();
    pf8g_flip();
    pf8g_reset();
    pf8g_cls(3);
    pf8g_flip();
}

// Commands the reader must skip, counting an error for each, while it still
// keeps its place in the stream of words.
static void t_malformed(void)
{
    raw(0x7F, 3, 0, NULL);            // unknown opcode with arguments
    raw(0x00, 0, 0, NULL);            // opcode 0 is not a command
    raw(PF8G_OP_CLS, 1, 5, NULL);     // CLS takes no argument words
    raw(PF8G_OP_FLIP, 2, 0, NULL);    // nor does FLIP
    raw(PF8G_OP_MAP, 2, 0, NULL);     // MAP needs three
    raw(PF8G_OP_VRAM_WRITE, 1, 0, NULL);  // VRAM_WRITE needs at least two
    pf8g_cls(12);
    pf8g_flip();
    raw(PF8G_OP_CAMERA, 0, 0, NULL);  // CAMERA needs one
    pf8g_cls(2);
    pf8g_flip();
}

// ---- P2: draw state and rectangles -------------------------------------------------

// Corners are inclusive (R1-U1) and may come in either order (R1-U2); both
// halves of a screen byte, and single-pixel and one-pixel-wide shapes.
static void t_rect(void)
{
    pf8g_cls(1);
    pf8g_rectfill(10, 10, 20, 15);          // even to even...
    pf8g_set_color(8);
    pf8g_rectfill(31, 11, 31, 11);          // one pixel, odd x
    pf8g_rectfill(32, 11, 32, 11);          // one pixel, even x
    pf8g_rectfill(45, 30, 41, 20);          // reversed corners
    pf8g_set_color(12);
    pf8g_rect(50, 50, 60, 60);              // outline
    pf8g_rect(71, 50, 61, 61);              // outline, reversed in x
    pf8g_rect(80, 70, 80, 90);              // a one-pixel-wide outline is a line
    pf8g_rect(85, 70, 99, 70);
    pf8g_rect(100, 100, 100, 100);
    pf8g_set_color(0);
    pf8g_rect(1, 1, 126, 126);              // just inside the screen
    pf8g_flip();
}

// Shapes partly or wholly off each side of the screen are clipped (R1-U8).
static void t_rect_clip(void)
{
    static const int boxes[][4] = {
        {-5, 10, 4, 20},     {123, 30, 132, 40},  {20, -6, 30, 3},     {40, 124, 50, 140},
        {-1, -1, 128, 128},  {0, 0, 0, 0},        {127, 127, 127, 127}, {128, 0, 140, 127},
        {0, 128, 127, 130},  {-20, 0, -1, 127},   {0, -20, 127, -1},   {-32768, 60, 32767, 61},
        {64, -32768, 65, 32767}, {32767, 32767, 32767, 32767}, {-32768, -32768, -32768, -32768},
    };
    pf8g_cls(0);
    for (unsigned i = 0; i < sizeof boxes / sizeof boxes[0]; i++) {
        pf8g_set_color(1 + i % 15);
        pf8g_rectfill(boxes[i][0], boxes[i][1], boxes[i][2], boxes[i][3]);
    }
    pf8g_flip();
    pf8g_cls(0);
    for (unsigned i = 0; i < sizeof boxes / sizeof boxes[0]; i++) {
        pf8g_set_color(1 + i % 15);
        pf8g_rect(boxes[i][0], boxes[i][1], boxes[i][2], boxes[i][3]);
    }
    pf8g_flip();
}

// The camera moves every shape; extreme camera values push coordinates
// past 16 bits, which must not wrap back onto the screen.
static void t_camera(void)
{
    static const int cams[][2] = {
        {0, 0}, {10, -7}, {-30, 25}, {127, 127}, {-128, 0}, {32767, 0}, {-32768, -32768}, {0, 32767},
    };
    for (unsigned i = 0; i < sizeof cams / sizeof cams[0]; i++) {
        pf8g_cls(1);
        pf8g_camera(cams[i][0], cams[i][1]);
        pf8g_set_color(7);
        pf8g_rectfill(20, 20, 60, 40);
        pf8g_rect(-10, -10, 10, 10);
        pf8g_rect(32760, 32760, 32767, 32767);
        pf8g_rectfill(-32768, -32768, -32760, -32700);
        pf8g_rect(cams[i][0] + 3, cams[i][1] + 3, cams[i][0] + 9, cams[i][1] + 9);  // always on screen
        pf8g_flip();
    }
    pf8g_reset();  // camera back to 0
    pf8g_rectfill(0, 0, 3, 3);
    pf8g_flip();
}

// Draw palette recolours shapes; screen palette goes out with FLIP; RESET,
// PAL_RESET and SET_COLOR behave as in the reference model.
static void t_palette(void)
{
    pf8g_cls(0);
    pf8g_rectfill(0, 0, 9, 9);              // colour 6: the starting colour (R1-U4)
    pf8g_pal(6, 11, PF8G_PAL_DRAW);
    pf8g_rectfill(10, 0, 19, 9);            // drawn as 11
    pf8g_pal(0, 15, PF8G_PAL_DRAW);
    pf8g_pal(15, 3, PF8G_PAL_DRAW);
    pf8g_set_color(15);
    pf8g_rectfill(20, 0, 29, 9);            // drawn as 3
    pf8g_set_color(0);
    pf8g_rect(30, 0, 39, 9);                // drawn as 15
    pf8g_cls(2);                            // CLS ignores the draw palette
    pf8g_rectfill(40, 0, 49, 9);
    pf8g_pal(2, 9, PF8G_PAL_SCREEN);
    pf8g_pal(9, 4, PF8G_PAL_SCREEN);
    pf8g_flip();                            // displayed through the screen palette
    for (int c = 0; c < 16; c++) {          // every entry of both palettes
        pf8g_pal(c, 15 - c, PF8G_PAL_DRAW);
        pf8g_pal(c, (c * 7) & 15, PF8G_PAL_SCREEN);
    }
    for (int c = 0; c < 16; c++) {
        pf8g_set_color(c);
        pf8g_rectfill(c * 8, 20, c * 8 + 7, 40);
    }
    pf8g_flip();
    pf8g_palt(3, true);                     // no visible effect until sprites (P4)
    pf8g_palt_mask(0x1234);
    pf8g_pal_reset();
    pf8g_rectfill(0, 50, 127, 60);
    pf8g_flip();
    pf8g_pal(6, 1, PF8G_PAL_DRAW);
    pf8g_pal(1, 2, PF8G_PAL_SCREEN);
    pf8g_reset();                           // both palettes and the colour back to the start
    pf8g_rectfill(0, 70, 127, 80);
    pf8g_flip();
}

// Many rectangles from a fixed pseudo-random sequence, with the camera and
// palette changing between them.
static uint32_t rng = 12345;
static int rnd(int n)
{
    rng = rng * 1103515245u + 12345u;
    return (int)((rng >> 16) % (uint32_t)n);
}

static void t_rect_random(void)
{
    for (int frame = 0; frame < 8; frame++) {
        pf8g_cls(rnd(16));
        for (int i = 0; i < 60; i++) {
            switch (rnd(8)) {
            case 0: pf8g_camera(rnd(80) - 40, rnd(80) - 40); break;
            case 1: pf8g_pal(rnd(16), rnd(16), rnd(2) ? PF8G_PAL_SCREEN : PF8G_PAL_DRAW); break;
            case 2: pf8g_set_color(rnd(16)); break;
            case 3: pf8g_rect(rnd(200) - 40, rnd(200) - 40, rnd(200) - 40, rnd(200) - 40); break;
            default: pf8g_rectfill(rnd(200) - 40, rnd(200) - 40, rnd(200) - 40, rnd(200) - 40); break;
            }
        }
        pf8g_flip();
    }
}

// ---- P3: VRAM_WRITE and VRAM_READ ---------------------------------------------------

static uint8_t pattern[4096];
static void make_pattern(void)
{
    for (int i = 0; i < (int)sizeof pattern; i++) pattern[i] = (uint8_t)(i * 37 + 11 + (i >> 8));
}

// Uploads of every length 0-9 at even and odd addresses, on the screen so
// they show, plus the edge cases of addresses and sizes.
static void t_vram_write(void)
{
    make_pattern();
    pf8g_cls(1);
    for (int len = 0; len <= 9; len++) {
        pf8g_vram_write(PF8G_SCREEN_BASE + len * 64 * 6, pattern + len, len);            // even
        pf8g_vram_write(PF8G_SCREEN_BASE + len * 64 * 6 + 64 * 3 + 21, pattern + 50, len); // odd
    }
    pf8g_flip();
    pf8g_vram_write(0xFFFD, pattern, 8);                    // wraps round to address 0
    pf8g_vram_write(0x16000 + 64 * 100, pattern + 7, 40);   // address bits above 16 are ignored
    pf8g_vram_write(0x6000 + 64 * 110, pattern, 1012);      // the most one command carries
    pf8g_vram_write(0x0100, pattern, 3000);                 // split by the SDK into three commands
    pf8g_rectfill(0, 0, 20, 20);                            // drawing still works
    pf8g_flip();
}

// VRAM_WRITE commands whose length doesn't fit their data words are errors;
// nothing is written and the next command is still read correctly.
static void t_vram_bad(void)
{
    const uint32_t data[] = {0x11111111, 0x22222222, 0x33333333, 0x44444444};
    uint32_t a[6];
    pf8g_cls(0);
    a[0] = 0x6000; a[1] = 5; a[2] = data[0];                    // 5 bytes, 1 word
    raw(PF8G_OP_VRAM_WRITE, 3, 0, a);
    a[1] = 0xFFFFFFFFu;                                         // a huge length
    raw(PF8G_OP_VRAM_WRITE, 3, 0, a);
    a[1] = 1;                                                   // 1 byte, no words
    raw(PF8G_OP_VRAM_WRITE, 2, 0, a);
    a[0] = 0x6100; a[1] = 3; a[2] = data[1]; a[3] = data[2]; a[4] = data[3]; a[5] = data[0];
    raw(PF8G_OP_VRAM_WRITE, 6, 0, a);                           // 3 bytes, 4 words: fine, extra words skipped
    a[0] = 0x6200; a[1] = 16;
    raw(PF8G_OP_VRAM_WRITE, 6, 0, a);                           // exactly fits
    a[1] = 0;
    raw(PF8G_OP_VRAM_WRITE, 2, 0, a);                           // nothing to write
    pf8g_rectfill(0, 30, 10, 40);
    pf8g_flip();
}

// Read-backs of every length 0-9 at even and odd addresses, wrapping, the
// largest the read-back FIFO holds, and reads between drawing.
static void t_vram_read(void)
{
    static uint8_t sink[8192];
    make_pattern();
    pf8g_vram_write(0x4000, pattern, 4096);
    pf8g_vram_write(0xFFF0, pattern + 100, 16);
    for (int len = 0; len <= 9; len++) {
        pf8g_vram_read(sink, 0x4000 + len * 10, len);
        pf8g_vram_read(sink, 0x4100 + len * 10 + 1, len);
    }
    pf8g_vram_read(sink, 0xFFFA, 12);       // wraps round to address 0
    pf8g_vram_read(sink, 0x4000, 4096);     // 1 024 words: the most one read may ask for
    pf8g_vram_read(sink, 0xF800, 4096);     // ...back to back: with a slow reader, the GPU waits
    pf8g_vram_read(sink, 0x3000, 4096 + 9); // the SDK splits a longer read in two
    raw_read(0x3000, 4097);                 // too long: an error, nothing sent (M2-Q1)
    raw_read(0x3000, 0xFFFFFFFFu);
    pf8g_vram_read(sink, 0x4003, 5);        // still in step afterwards
    pf8g_cls(5);
    pf8g_rectfill(10, 10, 50, 50);
    pf8g_vram_read(sink, PF8G_SCREEN_BASE + 64 * 10, 64);  // what was just drawn
    pf8g_flip();
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) (void)pf8g_mget(x * 31, y * 9);  // the SDK's own map reads
    pf8g_flip();
}

// ---- P4: sprites, text and the map ---------------------------------------------------

extern const uint8_t pf8_font_data[2048];  // the SDK's default font (sdk/assets)

// A sprite sheet where every pixel's colour depends on its position, so a
// sprite drawn from the wrong place or the wrong way round shows.
static void load_sheet(void)
{
    static uint8_t sheet[0x2000];
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x += 2) {
            int a = (x * 3 + y * 5 + (x >> 3) * 7) & 15, b = ((x + 1) * 3 + y * 5 + y / 7) & 15;
            sheet[y * 64 + x / 2] = (uint8_t)(a | b << 4);
        }
    pf8g_vram_write(PF8G_SPRITE_BASE, sheet, sizeof sheet);
}

static void spr(int n, int x, int y, int w, int h, bool fx, bool fy)
{
    pf8g_spr_desc d = {.n = n, .x = x, .y = y, .w = w, .h = h, .flip_x = fx, .flip_y = fy};
    pf8g_spr(&d);
}

// SPR: sprite numbers, block sizes, flips, the sheet's edges, the screen's
// edges, transparency and the draw palette.
static void t_spr(void)
{
    load_sheet();
    pf8g_cls(0);
    spr(0, 0, 0, 1, 1, false, false);
    spr(1, 10, 0, 1, 1, true, false);
    spr(17, 20, 0, 1, 1, false, true);
    spr(34, 30, 0, 1, 1, true, true);
    spr(15, 40, 0, 1, 1, false, false);      // the sheet's last column
    spr(255, 50, 0, 1, 1, false, false);     // its last sprite
    spr(5, 60, 0, 3, 2, false, false);       // a block of sprites
    spr(5, 90, 0, 3, 2, true, true);         // ...flipped: the whole block turns
    spr(14, 0, 20, 4, 1, false, false);      // runs off the sheet's right edge: dropped
    spr(14, 40, 20, 4, 1, true, false);      // ...flipped
    spr(240, 0, 30, 1, 3, false, false);     // off the bottom edge
    spr(240, 10, 30, 1, 3, false, true);
    spr(0, 30, 30, 16, 16, false, false);    // the whole sheet, clipped by the screen
    pf8g_flip();

    pf8g_cls(1);
    spr(3, -4, -4, 1, 1, false, false);      // partly off each edge of the screen
    spr(3, 124, -4, 1, 1, true, false);
    spr(3, -4, 124, 1, 1, false, true);
    spr(3, 124, 124, 1, 1, true, true);
    spr(3, -8, 50, 1, 1, false, false);      // just off
    spr(3, 128, 50, 1, 1, false, false);
    spr(0, -32768, -32768, 255, 255, false, false);  // as big as a block gets, far away
    spr(0, 32760, 32760, 255, 255, true, true);
    spr(7, 20, 20, 255, 2, false, false);    // 2 040 pixels wide, mostly off the sheet
    spr(7, 20, 40, 255, 2, true, false);
    pf8g_camera(-30, 10);
    spr(9, 0, 0, 2, 2, false, false);
    pf8g_camera(0, 0);
    pf8g_flip();

    pf8g_cls(2);
    pf8g_palt_mask(0);                       // nothing transparent
    spr(16, 0, 0, 2, 2, false, false);
    pf8g_palt_mask(0xFFFF);                  // everything transparent
    spr(16, 20, 0, 2, 2, false, false);
    pf8g_palt_mask(0x5A5A);                  // a mix
    spr(16, 40, 0, 2, 2, false, false);
    pf8g_palt(5, false);
    pf8g_palt(0, true);
    spr(16, 60, 0, 2, 2, true, false);
    for (int c = 0; c < 16; c++) pf8g_pal(c, (c + 3) & 15, PF8G_PAL_DRAW);
    pf8g_palt(8, true);                      // transparency tests the sprite's own colour, before the palette
    spr(16, 80, 0, 2, 2, false, false);
    pf8g_pal_reset();
    spr(16, 100, 0, 2, 2, false, false);
    pf8g_flip();
}

// GLYPH and pf8g_print: the SDK's font, every character code, colours, the
// draw palette, the camera and the screen's edges.
static void t_glyph(void)
{
    pf8g_vram_write(PF8G_FONT_BASE, pf8_font_data, sizeof pf8_font_data);
    pf8g_cls(0);
    pf8g_set_color(7);
    pf8g_print("HELLO, pico-f8!\nThe quick brown fox\njumps over 13 lazy dogs.", 1, 1);
    for (int code = 0; code < 256; code++) {       // every code, even 0-15 (the font's header)
        const uint32_t a[2] = {(uint32_t)code, PF8G_CMD_XY((code % 16) * 8, 30 + (code / 16) * 6)};
        pf8g_set_color(1 + code % 15);
        raw(PF8G_OP_GLYPH, 2, 0, a);
    }
    pf8g_flip();
    pf8g_cls(1);
    pf8g_set_color(10);
    pf8g_print("edge", -5, -3);
    pf8g_print("edge", 115, 124);
    pf8g_print("far", -32768, 32760);
    pf8g_pal(10, 2, PF8G_PAL_DRAW);
    pf8g_print("recoloured", 20, 40);
    pf8g_camera(-50, -50);
    pf8g_print("camera", 0, 0);
    pf8g_flip();
}

// A map whose cells use a mix of sprites (some 0, the empty cell), with
// flags that the layer mask picks from.
static void load_map(void)
{
    static uint8_t map[PF8G_MAP_WIDTH * PF8G_MAP_HEIGHT], flags[256];
    for (int i = 0; i < (int)sizeof map; i++) map[i] = (uint8_t)((i * 7 + i / 128 * 3) % 5 ? i * 13 + 1 : 0);
    for (int n = 0; n < 256; n++) flags[n] = (uint8_t)(n * 29);
    pf8g_vram_write(PF8G_MAP_BASE, map, sizeof map);
    pf8g_vram_write(PF8G_FLAGS_BASE, flags, sizeof flags);
}

static void map(int cx, int cy, int w, int h, int sx, int sy, int layers)
{
    // Sent directly: the SDK turns sizes of 0 into "to the map edge" and
    // never sends negative ones, and these tests want both.
    const uint32_t a[3] = {PF8G_CMD_XY(cx, cy), PF8G_CMD_XY(w, h), PF8G_CMD_XY(sx, sy)};
    raw(PF8G_OP_MAP, 3, (uint32_t)layers, a);
}

static void t_map(void)
{
    load_sheet();
    load_map();
    pf8g_cls(0);
    map(0, 0, 16, 16, 0, 0, 0);               // a screenful
    pf8g_flip();
    pf8g_cls(0);
    map(3, 2, 5, 4, 10, 10, 0);
    map(120, 28, 20, 10, 60, 60, 0);          // runs off the map's right and bottom edges
    map(-3, -2, 6, 5, 0, 70, 0);              // starts left of and above the map
    map(0, 0, 0, 5, 90, 0, 0);                // width 0: nothing
    map(0, 0, -4, 5, 90, 0, 0);               // negative width: nothing
    map(0, 0, 5, -1, 90, 0, 0);
    map(130, 0, 5, 5, 90, 0, 0);              // wholly off the map
    map(0, 40, 5, 5, 90, 0, 0);
    map(0, 0, 128, 32, -500, -100, 0);        // the whole map, mostly off the screen
    map(-32768, 0, 32767, 3, -32768, 100, 0); // far left: lands on the map's first columns
    map(0, 0, 4, 4, -30, 120, 0);             // cells partly off the screen
    pf8g_flip();
    for (int layers = 1; layers < 256; layers <<= 1) {
        pf8g_cls(1);
        map(0, 0, 16, 16, 0, 0, layers);      // only cells whose sprite has a flag in the mask
        pf8g_flip();
    }
    pf8g_cls(0);
    map(0, 0, 16, 16, 0, 0, 0x81);
    pf8g_camera(13, -9);
    pf8g_palt_mask(0x0F0F);
    pf8g_pal(4, 12, PF8G_PAL_DRAW);
    map(20, 10, 16, 16, 0, 0, 0);
    pf8g_flip();
}

// Everything at random: sprites, text, map, shapes and draw state.
static void t_draw_random(void)
{
    load_sheet();
    load_map();
    pf8g_vram_write(PF8G_FONT_BASE, pf8_font_data, sizeof pf8_font_data);
    rng = 777;
    for (int frame = 0; frame < 6; frame++) {
        pf8g_cls(rnd(16));
        for (int i = 0; i < 50; i++) {
            switch (rnd(10)) {
            case 0: pf8g_camera(rnd(60) - 30, rnd(60) - 30); break;
            case 1: pf8g_pal(rnd(16), rnd(16), rnd(2) ? PF8G_PAL_SCREEN : PF8G_PAL_DRAW); break;
            case 2: pf8g_palt_mask(rnd(0x10000)); break;
            case 3: pf8g_set_color(rnd(16)); break;
            case 4: pf8g_rectfill(rnd(160) - 20, rnd(160) - 20, rnd(160) - 20, rnd(160) - 20); break;
            case 5: {
                char text[6];
                for (int k = 0; k < 5; k++) text[k] = (char)(32 + rnd(95));
                text[5] = 0;
                pf8g_print(text, rnd(160) - 20, rnd(160) - 20);
                break;
            }
            case 6: map(rnd(140) - 6, rnd(40) - 4, rnd(20), rnd(20), rnd(160) - 20, rnd(160) - 20,
                        rnd(3) ? 0 : rnd(256)); break;
            default: spr(rnd(256), rnd(160) - 20, rnd(160) - 20, 1 + rnd(4), 1 + rnd(4), rnd(2), rnd(2)); break;
            }
        }
        pf8g_flip();
    }
}

// Not a test of drawing but a yardstick: each frame does one kind of work,
// so `gpu_tb -v` shows its cost (FLIP's share is printed apart). The
// numbers are in docs/planning/milestone2.md 4.5.
static void t_costs(void)
{
    static uint8_t full[PF8G_MAP_WIDTH * PF8G_MAP_HEIGHT];
    load_sheet();
    pf8g_vram_write(PF8G_FONT_BASE, pf8_font_data, sizeof pf8_font_data);
    memset(full, 1, sizeof full);                    // every cell drawn: the worst case
    pf8g_vram_write(PF8G_MAP_BASE, full, sizeof full);
    pf8g_palt_mask(0);                               // every pixel written
    pf8g_flip();                                     // frame 0: FLIP alone
    spr(1, 0, 0, 1, 1, false, false);
    pf8g_flip();                                     // frame 1: one 8 x 8 sprite
    for (int i = 0; i < 100; i++) spr(1 + i, (i % 16) * 8, (i / 16) * 8, 1, 1, false, false);
    pf8g_flip();                                     // frame 2: 100 sprites
    spr(0, 0, 0, 16, 16, false, false);
    pf8g_flip();                                     // frame 3: one sprite covering the screen
    map(0, 0, 16, 16, 0, 0, 0);
    pf8g_flip();                                     // frame 4: a screenful of map
    map(0, 0, 16, 16, 0, 0, 0x01);
    pf8g_flip();                                     // frame 5: the same with a layer mask
    map(0, 0, 128, 32, 0, 0, 0);
    pf8g_flip();                                     // frame 6: the whole map, mostly off screen
    pf8g_set_color(7);
    for (int row = 0; row < 21; row++) pf8g_print("0123456789ABCDEFGHIJKLMNOPQRSTUV", 0, row * 6);
    pf8g_flip();                                     // frame 7: a screenful of text (32 x 21)
}

// ---- P5: random and malformed commands ---------------------------------------------

// fuzz_<seed>: 8 frames of 150 random commands each. Most are well formed,
// with random flags and arguments drawn from values that find edge cases;
// about 1 in 20 is malformed (a random opcode, argument count or both).
// Written with raw(), not the SDK, so flag bits the SDK always clears and
// argument values it would never send get through too.

static uint32_t rnd32(void) { return (uint32_t)rnd(0x10000) << 16 | (uint32_t)rnd(0x10000); }

static int coord(void)  // a signed 16-bit coordinate: mostly near the screen, sometimes extreme
{
    switch (rnd(8)) {
    case 0: return -32768 + rnd(16);
    case 1: return 32767 - rnd(16);
    case 2: return (int16_t)rnd(0x10000);
    default: return rnd(170) - 20;
    }
}

static uint32_t xy(void) { return PF8G_CMD_XY(coord(), coord()); }

static void send(uint32_t op, uint32_t count, uint32_t flags, const uint32_t *args)
{
    pf8_port_gpu_write(PF8G_CMD_HEADER(op, count, flags));
    for (uint32_t i = 0; i < count; i++) pf8_port_gpu_write(args[i]);
}

static const uint8_t known_ops[] = {
    PF8G_OP_RESET, PF8G_OP_CLS, PF8G_OP_CAMERA, PF8G_OP_SET_COLOR, PF8G_OP_PAL, PF8G_OP_PAL_RESET,
    PF8G_OP_PALT, PF8G_OP_RECT, PF8G_OP_RECTFILL, PF8G_OP_SPR, PF8G_OP_MAP, PF8G_OP_GLYPH,
    PF8G_OP_VRAM_WRITE, PF8G_OP_VRAM_READ, PF8G_OP_FLIP,
};

static void fuzz_malformed(void)
{
    static uint32_t a[PF8G_CMD_MAX_ARGS];
    uint32_t op = rnd(4) ? known_ops[rnd(sizeof known_ops)] : (uint32_t)rnd(256);
    uint32_t count = rnd(8) ? (uint32_t)rnd(5) : (uint32_t)rnd(256);
    for (uint32_t i = 0; i < count; i++) a[i] = rnd32();
    send(op, count, (uint32_t)rnd(0x10000), a);   // sometimes well formed by chance: fine
}

static void fuzz_vram_write(void)
{
    static uint32_t a[2 + 8];
    uint32_t words = (uint32_t)rnd(9);
    a[0] = rnd(4) ? (uint32_t)rnd(0x10000) : rnd32();             // address bits above 16 are ignored
    switch (rnd(4)) {
    case 0: a[1] = words * 4 + 1 + (rnd(2) ? 0u : (uint32_t)rnd(8)); break;  // longer than its data: an error
    case 1: a[1] = rnd32(); break;
    default: a[1] = words * 4 - (words ? (uint32_t)rnd(4) : 0); break;
    }
    for (uint32_t i = 0; i < words; i++) a[2 + i] = rnd32();
    send(PF8G_OP_VRAM_WRITE, 2 + words, (uint32_t)rnd(0x10000), a);
}

static void fuzz_vram_read(void)
{
    uint32_t a[2];
    a[0] = rnd(4) ? (uint32_t)rnd(0x10000) : rnd32();
    switch (rnd(8)) {
    case 0: a[1] = PF8G_VRAM_READ_MAX - (uint32_t)rnd(4); break;   // the largest
    case 1: a[1] = PF8G_VRAM_READ_MAX + 1 + (rnd(2) ? 0u : (uint32_t)rnd(100)); break;  // too long: an error
    case 2: a[1] = rnd32(); break;
    default: a[1] = (uint32_t)rnd(40); break;
    }
    send(PF8G_OP_VRAM_READ, 2, (uint32_t)rnd(0x10000), a);
}

static void fuzz_command(void)
{
    uint32_t a[3], flags = (uint32_t)rnd(0x10000);
    int r = rnd(100);
    if (r < 5) {
        fuzz_malformed();
    } else if (r < 8) {
        fuzz_vram_write();
    } else if (r < 10) {
        fuzz_vram_read();
    } else if (r < 12) {
        send(rnd(3) ? PF8G_OP_CLS : PF8G_OP_FLIP, 0, flags, NULL);
    } else if (r < 13) {
        send(rnd(2) ? PF8G_OP_RESET : PF8G_OP_PAL_RESET, 0, flags, NULL);
    } else if (r < 22) {
        send(rnd(2) ? PF8G_OP_SET_COLOR : PF8G_OP_PAL, 0, flags, NULL);
    } else if (r < 26) {
        send(PF8G_OP_PALT, 0, flags, NULL);
    } else if (r < 30) {
        a[0] = rnd(4) ? PF8G_CMD_XY(rnd(80) - 40, rnd(80) - 40) : rnd32();
        send(PF8G_OP_CAMERA, 1, flags, a);
    } else if (r < 50) {                    // the second corner usually near the first
        a[0] = xy();
        a[1] = rnd(3) ? PF8G_CMD_XY(PF8G_CMD_X(a[0]) + rnd(40) - 20, PF8G_CMD_Y(a[0]) + rnd(40) - 20) : xy();
        send(rnd(2) ? PF8G_OP_RECT : PF8G_OP_RECTFILL, 2, flags, a);
    } else if (r < 72) {                    // n, w, h; sizes 0-4 sprites, or anything
        a[0] = rnd(4) ? (uint32_t)(rnd(256) | (rnd(5) << 8) | (rnd(5) << 16)) : rnd32();
        a[1] = xy();
        send(PF8G_OP_SPR, 2, flags, a);
    } else if (r < 86) {
        a[0] = rnd(4) ? (uint32_t)rnd(256) : rnd32();
        a[1] = xy();
        send(PF8G_OP_GLYPH, 2, flags, a);
    } else {                                // cell, size in cells, screen position
        a[0] = rnd(4) ? PF8G_CMD_XY(rnd(150) - 10, rnd(44) - 6) : rnd32();
        a[1] = rnd(4) ? PF8G_CMD_XY(rnd(22) - 2, rnd(22) - 2) : rnd32();
        a[2] = xy();
        send(PF8G_OP_MAP, 3, flags, a);
    }
}

static void t_fuzz(unsigned seed)
{
    load_sheet();
    load_map();
    pf8g_vram_write(PF8G_FONT_BASE, pf8_font_data, sizeof pf8_font_data);
    rng = seed * 2654435761u;
    for (int frame = 0; frame < 8; frame++) {
        for (int i = 0; i < 150; i++) fuzz_command();
        pf8g_flip();
    }
}

// ---- the list of traces --------------------------------------------------------

static const struct {
    const char *name;
    void (*fn)(void);
} traces[] = {
    {"flip_empty", t_flip_empty},
    {"cls", t_cls},
    {"reset", t_reset},
    {"malformed", t_malformed},
    {"rect", t_rect},
    {"rect_clip", t_rect_clip},
    {"camera", t_camera},
    {"palette", t_palette},
    {"rect_random", t_rect_random},
    {"vram_write", t_vram_write},
    {"vram_bad", t_vram_bad},
    {"vram_read", t_vram_read},
    {"spr", t_spr},
    {"glyph", t_glyph},
    {"map", t_map},
    {"draw_random", t_draw_random},
    {"costs", t_costs},
};

static FILE *open_trace(const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.trace", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) perror(path);
    return f;
}

// gpu_traces <out-dir> [fuzz-seeds]: writes every trace above, then
// fuzz_1.trace ... fuzz_<fuzz-seeds>.trace.
int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s <out-dir> [fuzz-seeds]\n", argv[0]);
        return 2;
    }
    for (size_t i = 0; i < sizeof traces / sizeof traces[0]; i++) {
        if (!(out = open_trace(argv[1], traces[i].name))) return 1;
        traces[i].fn();
        fclose(out);
    }
    unsigned seeds = argc == 3 ? (unsigned)atoi(argv[2]) : 0;
    for (unsigned seed = 1; seed <= seeds; seed++) {
        char name[32];
        snprintf(name, sizeof name, "fuzz_%u", seed);
        if (!(out = open_trace(argv[1], name))) return 1;
        t_fuzz(seed);
        fclose(out);
    }
    return 0;
}
