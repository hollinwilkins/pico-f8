#include "png_util.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>

#include "pf8_palette.h"

bool png_read_rgba(const char *path, uint8_t **rgba, int *w, int *h)
{
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, path)) {
        fprintf(stderr, "%s: %s\n", path, image.message);
        return false;
    }
    image.format = PNG_FORMAT_RGBA;
    uint8_t *buf = malloc(PNG_IMAGE_SIZE(image));
    if (!buf || !png_image_finish_read(&image, NULL, buf, 0, NULL)) {
        fprintf(stderr, "%s: %s\n", path, image.message);
        free(buf);
        png_image_free(&image);
        return false;
    }
    *rgba = buf;
    *w = (int)image.width;
    *h = (int)image.height;
    return true;
}

bool png_write_indexed(const char *path, const uint8_t *idx, int w, int h, int scale)
{
    if (scale < 1) scale = 1;
    int ow = w * scale, oh = h * scale;
    uint8_t *rgb = malloc((size_t)ow * oh * 3);
    if (!rgb) return false;
    for (int y = 0; y < oh; y++) {
        for (int x = 0; x < ow; x++) {
            uint32_t c = pf8_palette_rgb[idx[(y / scale) * w + x / scale] & 0x0F];
            uint8_t *p = &rgb[((size_t)y * ow + x) * 3];
            p[0] = (uint8_t)(c >> 16);
            p[1] = (uint8_t)(c >> 8);
            p[2] = (uint8_t)c;
        }
    }
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    image.width = (png_uint_32)ow;
    image.height = (png_uint_32)oh;
    image.format = PNG_FORMAT_RGB;
    bool ok = png_image_write_to_file(&image, path, 0, rgb, 0, NULL);
    if (!ok) fprintf(stderr, "%s: %s\n", path, image.message);
    free(rgb);
    return ok;
}

int png_palette_index(uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t c = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    for (int i = 0; i < 16; i++)
        if (pf8_palette_rgb[i] == c) return i;
    return -1;
}
