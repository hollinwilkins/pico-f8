// Small libpng helpers for the host tools: read any PNG as 8-bit RGBA, and
// write colour-index (0-15) images as RGB PNGs using the pico-f8 palette.
#ifndef PNG_UTIL_H
#define PNG_UTIL_H

#include <stdbool.h>
#include <stdint.h>

// Read a PNG into a newly allocated RGBA buffer (free() it). False on error.
bool png_read_rgba(const char *path, uint8_t **rgba, int *w, int *h);

// Write palette indices (0-15) as an RGB PNG, each pixel scaled up `scale`
// times. False on error.
bool png_write_indexed(const char *path, const uint8_t *idx, int w, int h, int scale);

// Palette index of an RGB colour, or -1 if it is not one of the 16 colours.
int png_palette_index(uint8_t r, uint8_t g, uint8_t b);

#endif
