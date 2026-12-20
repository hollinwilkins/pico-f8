// The SDK's connection to whatever runs it. Each runtime implements these:
// the desktop runtime passes words to the C reference model; the RISC-V
// runtime (milestone M3) will write hardware registers.
#ifndef PF8_PORT_H
#define PF8_PORT_H

#include <stdint.h>

void pf8_port_gpu_write(uint32_t word);  // one command word to the GPU
uint32_t pf8_port_gpu_read(void);        // next word from the read-back port
int pf8_port_buttons(int player);        // current button bits
void pf8_port_print(const char *s);      // debug text

// The game's assets, as the SDK uploads them to the GPU at start-up. They
// come from the game's .pf8 cart (sdk/include/pf8cart.h): on the console
// from the cart buffer, on the desktop from the cart file read at start-up.
typedef struct pf8_assets {
    const uint8_t *gfx;    // sprite sheet, at PF8G_SPRITE_BASE
    int gfx_len;
    const uint8_t *map;    // map cells, at PF8G_MAP_BASE
    int map_len;
    const uint8_t *flags;  // sprite flags, at PF8G_FLAGS_BASE
    int flags_len;
} pf8_assets;

// The runtime's assets; NULL for none.
const pf8_assets *pf8_port_assets(void);

// Fills *out from a cart that has passed pf8cart_check: its GFX, MAP and
// FLAGS sections, each cut to the size of its place in VRAM.
void pf8__assets_from_cart(const uint8_t *cart, pf8_assets *out);

// Called by the runtime.
void pf8__startup(unsigned seed);  // reset GPU, upload font and assets, pf8_init
void pf8__frame(void);             // one frame: input, pf8_update, pf8_draw, flip

#endif
