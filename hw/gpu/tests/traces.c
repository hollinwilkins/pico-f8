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
};

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <out-dir>\n", argv[0]);
        return 2;
    }
    for (size_t i = 0; i < sizeof traces / sizeof traces[0]; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.trace", argv[1], traces[i].name);
        out = fopen(path, "wb");
        if (!out) {
            perror(path);
            return 1;
        }
        traces[i].fn();
        fclose(out);
    }
    return 0;
}
