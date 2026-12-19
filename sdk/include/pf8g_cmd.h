// GPU command encoding, shared by the SDK (which writes commands), the C
// reference model (which runs them) and the hardware test benches.
//
// Every command is a header word followed by argument words:
//
//   header: [31:24] opcode  [23:16] argument word count  [15:0] flags
//
// Points pack two signed 16-bit values into one word: x in bits 15:0 and
// y in bits 31:16. Colours are 0-15. Shapes and text draw in the current
// colour, which only SET_COLOR changes.
#ifndef PF8G_CMD_H
#define PF8G_CMD_H

#include <stdint.h>

#define PF8G_CMD_HEADER(op, count, flags) \
    (((uint32_t)(op) << 24) | ((uint32_t)(count) << 16) | ((uint32_t)(flags) & 0xFFFFu))
#define PF8G_CMD_OP(h) ((h) >> 24)
#define PF8G_CMD_COUNT(h) (((h) >> 16) & 0xFFu)
#define PF8G_CMD_FLAGS(h) ((h) & 0xFFFFu)

#define PF8G_CMD_XY(x, y) (((uint32_t)(uint16_t)(int16_t)(x)) | ((uint32_t)(uint16_t)(int16_t)(y) << 16))
#define PF8G_CMD_X(w) ((int)(int16_t)((w) & 0xFFFFu))
#define PF8G_CMD_Y(w) ((int)(int16_t)((w) >> 16))

#define PF8G_CMD_MAX_ARGS 255u   // the count field is 8 bits

// The most bytes one VRAM_READ may ask for: what the read-back port holds
// (1 024 words). A longer read is a malformed command.
#define PF8G_VRAM_READ_MAX 4096u

enum pf8g_opcode {
    // Draw state
    PF8G_OP_RESET = 0x01,      // no args. Default draw state and base addresses
    PF8G_OP_CLS = 0x02,        // flags: colour. Clears the screen, resets the clip
    PF8G_OP_CAMERA = 0x03,     // arg0: xy offset
    PF8G_OP_SET_COLOR = 0x04,  // flags: colour
    PF8G_OP_PAL = 0x05,        // flags: [3:0] c0, [7:4] c1, [8] 0 = draw, 1 = screen
    PF8G_OP_PAL_RESET = 0x06,  // no args. Identity palettes; only colour 0 transparent
    PF8G_OP_PALT = 0x07,       // flags: transparency mask, bit 15 = colour 0

    // Primitives
    PF8G_OP_RECT = 0x10,       // arg0: xy0, arg1: xy1
    PF8G_OP_RECTFILL = 0x11,   // arg0: xy0, arg1: xy1

    // Sprites, map, text
    PF8G_OP_SPR = 0x20,        // flags: [0] flip x, [1] flip y.
                               // arg0: [7:0] n, [15:8] w, [23:16] h (sprites). arg1: xy
    PF8G_OP_MAP = 0x21,        // flags: layer mask. arg0: cell xy, arg1: size xy (cells),
                               // arg2: screen xy
    PF8G_OP_GLYPH = 0x22,      // arg0: character code, arg1: xy

    // Video memory
    PF8G_OP_VRAM_WRITE = 0x30, // arg0: address, arg1: byte count, then the bytes,
                               // packed 4 per word, first byte in bits 7:0
    PF8G_OP_VRAM_READ = 0x31,  // arg0: address, arg1: byte count, at most
                               // PF8G_VRAM_READ_MAX. The bytes come back through the
                               // read-back port, packed the same way

    // Frames
    PF8G_OP_FLIP = 0x40,       // no args. Copies the screen to the display buffer
};

// Default video memory layout, set by RESET (mirrors PICO-8's).
#define PF8G_VRAM_SIZE 0x10000
#define PF8G_SPRITE_BASE 0x0000
#define PF8G_MAP_BASE 0x2000
#define PF8G_MAP_WIDTH 128
#define PF8G_MAP_HEIGHT 32
#define PF8G_FLAGS_BASE 0x3000
#define PF8G_FONT_BASE 0x5600
#define PF8G_SCREEN_BASE 0x6000

#define PF8G_SCREEN_W 128
#define PF8G_SCREEN_H 128

#endif
