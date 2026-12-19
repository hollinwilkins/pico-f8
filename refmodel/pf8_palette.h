// The 16 display colours (PICO-8's palette, CC-0), as 0xRRGGBB.
// Source: docs/research/r1-pico8-behaviour.md, Appendix A.
#ifndef PF8_PALETTE_H
#define PF8_PALETTE_H

#include <stdint.h>

static const uint32_t pf8_palette_rgb[16] = {
    0x000000, 0x1D2B53, 0x7E2553, 0x008751, 0xAB5236, 0x5F574F, 0xC2C3C7, 0xFFF1E8,
    0xFF004D, 0xFFA300, 0xFFEC27, 0x00E756, 0x29ADFF, 0x83769C, 0xFF77A8, 0xFFCCAA,
};

#endif
