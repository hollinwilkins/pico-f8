// GPU calls: each packs command words (pf8g_cmd.h) and sends them through
// the port. Nothing here draws; the GPU (or the reference model) does.
#include "pf8g.h"
#include "pf8g_cmd.h"
#include "pf8_port.h"

#include <string.h>

static void send(uint32_t word) { pf8_port_gpu_write(word); }

// The SDK remembers the transparency mask so pf8g_palt can change one bit.
static uint16_t palt_mask = 0x8000;  // only colour 0 transparent

void pf8g_flip(void) { send(PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0)); }

void pf8g_reset(void)
{
    palt_mask = 0x8000;
    send(PF8G_CMD_HEADER(PF8G_OP_RESET, 0, 0));
}

void pf8g_cls(int col)
{
    send(PF8G_CMD_HEADER(PF8G_OP_CLS, 0, col < 0 ? 0 : (col & 0x0F)));
}

void pf8g_camera(int x, int y)
{
    send(PF8G_CMD_HEADER(PF8G_OP_CAMERA, 1, 0));
    send(PF8G_CMD_XY(x, y));
}

void pf8g_set_color(int col) { send(PF8G_CMD_HEADER(PF8G_OP_SET_COLOR, 0, (uint32_t)col & 0x0Fu)); }

void pf8g_pal(int c0, int c1, int which)
{
    uint32_t flags = ((uint32_t)c0 & 0x0Fu) | (((uint32_t)c1 & 0x0Fu) << 4) |
                     ((which == PF8G_PAL_SCREEN ? 1u : 0u) << 8);
    send(PF8G_CMD_HEADER(PF8G_OP_PAL, 0, flags));
}

void pf8g_pal_reset(void)
{
    palt_mask = 0x8000;
    send(PF8G_CMD_HEADER(PF8G_OP_PAL_RESET, 0, 0));
}

void pf8g_palt_mask(int mask)
{
    palt_mask = (uint16_t)mask;
    send(PF8G_CMD_HEADER(PF8G_OP_PALT, 0, palt_mask));
}

void pf8g_palt(int col, bool transparent)
{
    uint16_t bit = (uint16_t)(0x8000u >> (col & 0x0F));
    pf8g_palt_mask(transparent ? (palt_mask | bit) : (palt_mask & ~bit));
}

static void rect_cmd(int op, int x0, int y0, int x1, int y1)
{
    send(PF8G_CMD_HEADER(op, 2, 0));
    send(PF8G_CMD_XY(x0, y0));
    send(PF8G_CMD_XY(x1, y1));
}

void pf8g_rect(int x0, int y0, int x1, int y1) { rect_cmd(PF8G_OP_RECT, x0, y0, x1, y1); }

void pf8g_rectfill(int x0, int y0, int x1, int y1)
{
    rect_cmd(PF8G_OP_RECTFILL, x0, y0, x1, y1);
}

void pf8g_spr(const pf8g_spr_desc *d)
{
    uint32_t w = d->w > 0 ? (uint32_t)d->w : 1u;
    uint32_t h = d->h > 0 ? (uint32_t)d->h : 1u;
    uint32_t flags = (d->flip_x ? 1u : 0u) | (d->flip_y ? 2u : 0u);
    send(PF8G_CMD_HEADER(PF8G_OP_SPR, 2, flags));
    send(((uint32_t)d->n & 0xFFu) | ((w & 0xFFu) << 8) | ((h & 0xFFu) << 16));
    send(PF8G_CMD_XY(d->x, d->y));
}

void pf8g_map(const pf8g_map_desc *d)
{
    int w = d->cel_w > 0 ? d->cel_w : PF8G_MAP_WIDTH - d->cel_x;
    int h = d->cel_h > 0 ? d->cel_h : PF8G_MAP_HEIGHT - d->cel_y;
    if (w <= 0 || h <= 0) return;
    send(PF8G_CMD_HEADER(PF8G_OP_MAP, 3, (uint32_t)d->layers & 0xFFu));
    send(PF8G_CMD_XY(d->cel_x, d->cel_y));
    send(PF8G_CMD_XY(w, h));
    send(PF8G_CMD_XY(d->sx, d->sy));
}

void pf8g_vram_write(int dst, const void *src, int len)
{
    const uint8_t *bytes = (const uint8_t *)src;
    // Each command carries at most this many data bytes (two words are the
    // address and length).
    const int max_bytes = (int)(PF8G_CMD_MAX_ARGS - 2) * 4;
    while (len > 0) {
        int n = len < max_bytes ? len : max_bytes;
        int words = (n + 3) / 4;
        send(PF8G_CMD_HEADER(PF8G_OP_VRAM_WRITE, 2 + words, 0));
        send((uint32_t)dst);
        send((uint32_t)n);
        for (int i = 0; i < words; i++) {
            uint32_t w = 0;
            for (int b = 0; b < 4; b++) {
                int k = i * 4 + b;
                if (k < n) w |= (uint32_t)bytes[k] << (8 * b);
            }
            send(w);
        }
        dst += n;
        bytes += n;
        len -= n;
    }
}

void pf8g_vram_read(void *dst, int src, int len)
{
    uint8_t *bytes = (uint8_t *)dst;
    // One command reads at most PF8G_VRAM_READ_MAX bytes: longer reads go
    // in pieces, each read back before the next is sent.
    while (len > 0) {
        int n = len < (int)PF8G_VRAM_READ_MAX ? len : (int)PF8G_VRAM_READ_MAX;
        send(PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0));
        send((uint32_t)src);
        send((uint32_t)n);
        for (int i = 0; i < n; i += 4) {
            uint32_t w = pf8_port_gpu_read();
            for (int b = 0; b < 4 && i + b < n; b++) bytes[i + b] = (uint8_t)(w >> (8 * b));
        }
        src += n;
        bytes += n;
        len -= n;
    }
}

int pf8g_mget(int x, int y)
{
    if (x < 0 || y < 0 || x >= PF8G_MAP_WIDTH || y >= PF8G_MAP_HEIGHT) return 0;
    uint8_t v;
    pf8g_vram_read(&v, PF8G_MAP_BASE + y * PF8G_MAP_WIDTH + x, 1);
    return v;
}

int pf8g_fget(int n)
{
    uint8_t v;
    pf8g_vram_read(&v, PF8G_FLAGS_BASE + (n & 0xFF), 1);
    return v;
}

bool pf8g_fget_bit(int n, int bit) { return (pf8g_fget(n) >> (bit & 7)) & 1; }

// Characters below 128 are 4 pixels wide, the symbols from 128 up are 8.
// A newline returns to the starting x and moves down 6 pixels.
int pf8g_print(const char *s, int x, int y)
{
    int start_x = x, right = x;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '\n') {
            x = start_x;
            y += 6;
            continue;
        }
        if (*p < 16) continue;  // codes 0-15 hold the font's header, not glyphs
        send(PF8G_CMD_HEADER(PF8G_OP_GLYPH, 2, 0));
        send(*p);
        send(PF8G_CMD_XY(x, y));
        x += *p < 128 ? 4 : 8;
        if (x > right) right = x;
    }
    return right;
}
