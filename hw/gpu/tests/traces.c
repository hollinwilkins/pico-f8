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

// ---- the list of traces --------------------------------------------------------

static const struct {
    const char *name;
    void (*fn)(void);
} traces[] = {
    {"flip_empty", t_flip_empty},
    {"cls", t_cls},
    {"reset", t_reset},
    {"malformed", t_malformed},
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
