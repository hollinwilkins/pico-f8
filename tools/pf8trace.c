// pf8trace: measures the GPU work in a command trace, frame by frame, by
// running it through the reference model.
//
//   pf8trace <trace> [skip]   report per-frame averages and maxima,
//                             ignoring the first `skip` frames (start-up)
//
// A trace is the desktop runtime's --record-trace file: command words,
// 32-bit little-endian, with FLIP ending each frame.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pf8ref.h"

typedef struct frame_stats {
    uint64_t words, commands, tested, written, vram, by_op[256];
} frame_stats;

static void add_max(frame_stats *max, const frame_stats *f)
{
    if (f->words > max->words) max->words = f->words;
    if (f->commands > max->commands) max->commands = f->commands;
    if (f->tested > max->tested) max->tested = f->tested;
    if (f->written > max->written) max->written = f->written;
    if (f->vram > max->vram) max->vram = f->vram;
}

static const char *op_name(int op)
{
    switch (op) {
    case PF8G_OP_RESET: return "RESET";
    case PF8G_OP_CLS: return "CLS";
    case PF8G_OP_CAMERA: return "CAMERA";
    case PF8G_OP_SET_COLOR: return "SET_COLOR";
    case PF8G_OP_PAL: return "PAL";
    case PF8G_OP_PAL_RESET: return "PAL_RESET";
    case PF8G_OP_PALT: return "PALT";
    case PF8G_OP_RECT: return "RECT";
    case PF8G_OP_RECTFILL: return "RECTFILL";
    case PF8G_OP_SPR: return "SPR";
    case PF8G_OP_MAP: return "MAP";
    case PF8G_OP_GLYPH: return "GLYPH";
    case PF8G_OP_VRAM_WRITE: return "VRAM_WRITE";
    case PF8G_OP_VRAM_READ: return "VRAM_READ";
    case PF8G_OP_FLIP: return "FLIP";
    default: return "?";
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: pf8trace <trace> [skip-frames]\n");
        return 2;
    }
    long skip = argc > 2 ? atol(argv[2]) : 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    static pf8ref g;
    pf8ref_init(&g);

    frame_stats cur = {0}, sum = {0}, max = {0};
    long frames = 0, counted = 0;
    uint8_t b[4];
    uint64_t pending_words = 0;
    int expect = -1;  // argument words left in the current command; -1 = header next
    int op = 0;
    while (fread(b, 1, 4, f) == 4) {
        uint32_t w = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
        uint64_t t0 = g.stat_pixels_tested, w0 = g.stat_pixels_written, v0 = g.stat_vram_bytes;
        pf8ref_write(&g, w);
        uint32_t dummy;
        while (pf8ref_read(&g, &dummy)) {}  // the game read these back
        cur.words++;
        pending_words++;
        cur.tested += g.stat_pixels_tested - t0;
        cur.written += g.stat_pixels_written - w0;
        cur.vram += g.stat_vram_bytes - v0;
        if (expect < 0) {
            op = (int)PF8G_CMD_OP(w);
            expect = (int)PF8G_CMD_COUNT(w);
            cur.commands++;
            cur.by_op[op]++;
        } else {
            expect--;
        }
        if (expect == 0) {
            expect = -1;
            if (op == PF8G_OP_FLIP) {
                if (frames >= skip) {
                    sum.words += cur.words;
                    sum.commands += cur.commands;
                    sum.tested += cur.tested;
                    sum.written += cur.written;
                    sum.vram += cur.vram;
                    for (int i = 0; i < 256; i++) sum.by_op[i] += cur.by_op[i];
                    add_max(&max, &cur);
                    counted++;
                }
                frames++;
                memset(&cur, 0, sizeof cur);
            }
        }
    }
    fclose(f);
    if (counted == 0) {
        printf("no frames after skipping %ld\n", skip);
        return 1;
    }
    printf("%ld frames (%ld skipped)\n", counted, skip);
    printf("%-22s %10s %10s\n", "per frame", "average", "maximum");
    printf("%-22s %10.0f %10llu\n", "command words", (double)sum.words / counted, (unsigned long long)max.words);
    printf("%-22s %10.0f %10llu\n", "commands", (double)sum.commands / counted, (unsigned long long)max.commands);
    printf("%-22s %10.0f %10llu\n", "pixels visited", (double)sum.tested / counted, (unsigned long long)max.tested);
    printf("%-22s %10.0f %10llu\n", "pixels written", (double)sum.written / counted, (unsigned long long)max.written);
    printf("%-22s %10.0f %10llu\n", "VRAM bytes written", (double)sum.vram / counted, (unsigned long long)max.vram);
    printf("commands per frame by type (average):\n");
    for (int i = 0; i < 256; i++)
        if (sum.by_op[i]) printf("  %-12s %8.1f\n", op_name(i), (double)sum.by_op[i] / counted);
    return 0;
}
