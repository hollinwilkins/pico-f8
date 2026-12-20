// C reference model of the pico-f8 GPU.
//
// It runs the same command words the hardware GPU will (sdk/include/
// pf8g_cmd.h) and is the source of truth the hardware is checked against,
// so it is written to be easy to read rather than fast.
#ifndef PF8REF_H
#define PF8REF_H

#include <stdbool.h>
#include <stdint.h>

#include "pf8g_cmd.h"

#define PF8REF_READBACK_WORDS (PF8G_VRAM_READ_MAX / 4)

typedef struct pf8ref {
    uint8_t vram[PF8G_VRAM_SIZE];

    // Draw state
    int camera_x, camera_y;
    int clip_x0, clip_y0, clip_x1, clip_y1;  // inclusive
    int pen;                                 // current draw colour
    uint8_t draw_pal[16];
    uint8_t screen_pal[16];
    uint16_t transparent;  // bit 15 - i set: colour i is transparent in sprites

    // Display buffer: the last flipped screen and its screen palette.
    uint8_t display[PF8G_SCREEN_W * PF8G_SCREEN_H / 2];
    uint8_t display_pal[16];
    uint32_t flips;

    // Command being assembled from incoming words.
    uint32_t header;
    uint32_t args[PF8G_CMD_MAX_ARGS];
    unsigned arg_count;
    bool have_header;

    // Read-back port (VRAM_READ results waiting to be read).
    uint32_t readback[PF8REF_READBACK_WORDS];
    unsigned rb_head, rb_count;

    unsigned errors;  // malformed commands seen

    // Work counters, for sizing the hardware (never reset by commands).
    uint64_t stat_commands;      // commands run
    uint64_t stat_pixels_tested; // pixels the drawing loops visited (on-screen ones only)
    uint64_t stat_pixels_written;
    uint64_t stat_vram_bytes;    // bytes written by VRAM_WRITE and CLS
} pf8ref;

// Power-on state: VRAM cleared, default draw state.
void pf8ref_init(pf8ref *g);

// Feed one command word. Commands run as soon as their last word arrives.
void pf8ref_write(pf8ref *g, uint32_t word);

// Take one word from the read-back port; false if it is empty.
bool pf8ref_read(pf8ref *g, uint32_t *word);

// The display buffer as shown: 128 x 128 colour indices, row by row, with
// the screen palette applied.
void pf8ref_frame(const pf8ref *g, uint8_t out[PF8G_SCREEN_W * PF8G_SCREEN_H]);

// One pixel of the draw target (screen in VRAM), for tests.
int pf8ref_pget(const pf8ref *g, int x, int y);

#endif
