// C reference model of the pico-f8 GPU. See pf8ref.h.
//
// Drawing rules follow docs/research/r1-pico8-behaviour.md, including the
// choices R1-U1 to R1-U8 for behaviour PICO-8's manual leaves open:
//   U1 rect corners are inclusive       U2 reversed corners are swapped
//   U4 the draw colour starts at 6      U5 palt: colour i is bit 15 - i
//   U7 sprite n is at column n % 16, row n / 16 of the sheet
//   U8 pixels outside the screen (or clip rectangle) are dropped
#include "pf8ref.h"

#include <string.h>

// ---- VRAM pixel access: 4 bits per pixel, low nibble = left pixel --------

static int get4(const uint8_t *vram, int base, int x, int y)
{
    uint8_t b = vram[(base + y * 64 + x / 2) & 0xFFFF];
    return (x & 1) ? (b >> 4) : (b & 0x0F);
}

static void set4(uint8_t *vram, int base, int x, int y, int c)
{
    uint8_t *b = &vram[(base + y * 64 + x / 2) & 0xFFFF];
    *b = (x & 1) ? (uint8_t)((*b & 0x0F) | (c << 4)) : (uint8_t)((*b & 0xF0) | c);
}

int pf8ref_pget(const pf8ref *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= PF8G_SCREEN_W || y >= PF8G_SCREEN_H) return 0;
    return get4(g->vram, PF8G_SCREEN_BASE, x, y);
}

// ---- draw state ----------------------------------------------------------

static void reset_palettes(pf8ref *g)
{
    for (int i = 0; i < 16; i++) g->draw_pal[i] = g->screen_pal[i] = (uint8_t)i;
    g->transparent = 0x8000;  // only colour 0
}

static void reset_clip(pf8ref *g)
{
    g->clip_x0 = 0;
    g->clip_y0 = 0;
    g->clip_x1 = PF8G_SCREEN_W - 1;
    g->clip_y1 = PF8G_SCREEN_H - 1;
}

static void reset_state(pf8ref *g)
{
    g->camera_x = g->camera_y = 0;
    reset_clip(g);
    g->pen = 6;  // R1-U4
    reset_palettes(g);
}

void pf8ref_init(pf8ref *g)
{
    memset(g, 0, sizeof *g);
    reset_state(g);
    for (int i = 0; i < 16; i++) g->display_pal[i] = (uint8_t)i;
}

// ---- the pixel stage: every drawn pixel goes through one of these --------

// Shapes and text: camera, clip, then the draw palette.
static void plot(pf8ref *g, int x, int y, int col)
{
    g->stat_pixels_tested++;
    x -= g->camera_x;
    y -= g->camera_y;
    if (x < g->clip_x0 || x > g->clip_x1 || y < g->clip_y0 || y > g->clip_y1) return;
    set4(g->vram, PF8G_SCREEN_BASE, x, y, g->draw_pal[col & 0x0F]);
    g->stat_pixels_written++;
}

// Sprite pixels: transparency is decided by the sprite's own colour, before
// the draw palette recolours it.
static void plot_sprite(pf8ref *g, int x, int y, int src)
{
    if (g->transparent & (0x8000u >> src)) {
        g->stat_pixels_tested++;
        return;
    }
    plot(g, x, y, src);
}

// The drawing loops below visit only the part of a shape that plot() could
// draw: the clip rectangle, moved by the camera. Skipping the rest changes
// no pixel, and keeps a command with 16-bit corners from taking billions of
// steps. Each loop's range is [lo, hi] clamped to [*from, *to].
static int max_int(int a, int b) { return a > b ? a : b; }
static int min_int(int a, int b) { return a < b ? a : b; }

static void visible_x(const pf8ref *g, int *from, int *to)
{
    *from = max_int(*from, g->clip_x0 + g->camera_x);
    *to = min_int(*to, g->clip_x1 + g->camera_x);
}

static void visible_y(const pf8ref *g, int *from, int *to)
{
    *from = max_int(*from, g->clip_y0 + g->camera_y);
    *to = min_int(*to, g->clip_y1 + g->camera_y);
}

// ---- commands ------------------------------------------------------------

static void cmd_cls(pf8ref *g, int col)
{
    uint8_t byte = (uint8_t)((col & 0x0F) | ((col & 0x0F) << 4));
    memset(&g->vram[PF8G_SCREEN_BASE], byte, PF8G_SCREEN_W * PF8G_SCREEN_H / 2);
    g->stat_vram_bytes += PF8G_SCREEN_W * PF8G_SCREEN_H / 2;
    reset_clip(g);
}

static void order(int *a, int *b)  // R1-U2
{
    if (*a > *b) {
        int t = *a;
        *a = *b;
        *b = t;
    }
}

static void cmd_rect(pf8ref *g, uint32_t p0, uint32_t p1, int col, bool fill)
{
    int x0 = PF8G_CMD_X(p0), y0 = PF8G_CMD_Y(p0);
    int x1 = PF8G_CMD_X(p1), y1 = PF8G_CMD_Y(p1);
    order(&x0, &x1);
    order(&y0, &y1);
    int xa = x0, xb = x1, ya = y0, yb = y1;  // the visible part; edges still from x0..y1
    visible_x(g, &xa, &xb);
    visible_y(g, &ya, &yb);
    for (int y = ya; y <= yb; y++)
        for (int x = xa; x <= xb; x++)
            if (fill || y == y0 || y == y1 || x == x0 || x == x1) plot(g, x, y, col);
}

// Draw a w x h block of 8x8 sprites starting at sprite n, at screen (x, y).
static void draw_sprite(pf8ref *g, int n, int w, int h, int x, int y, bool flip_x, bool flip_y)
{
    int sheet_x = (n % 16) * 8, sheet_y = (n / 16) * 8;  // R1-U7
    int pw = w * 8, ph = h * 8;
    int xa = x, xb = x + pw - 1, ya = y, yb = y + ph - 1;  // visible screen columns and rows
    visible_x(g, &xa, &xb);
    visible_y(g, &ya, &yb);
    for (int dy = ya - y; dy <= yb - y; dy++) {
        for (int dx = xa - x; dx <= xb - x; dx++) {
            int sx = sheet_x + (flip_x ? pw - 1 - dx : dx);
            int sy = sheet_y + (flip_y ? ph - 1 - dy : dy);
            if (sx >= 128 || sy >= 128) continue;  // off the sheet
            plot_sprite(g, x + dx, y + dy, get4(g->vram, PF8G_SPRITE_BASE, sx, sy));
        }
    }
}

static void cmd_spr(pf8ref *g, uint32_t flags, uint32_t a0, uint32_t xy)
{
    int n = (int)(a0 & 0xFF), w = (int)((a0 >> 8) & 0xFF), h = (int)((a0 >> 16) & 0xFF);
    draw_sprite(g, n, w, h, PF8G_CMD_X(xy), PF8G_CMD_Y(xy), flags & 1, (flags >> 1) & 1);
}

static void cmd_map(pf8ref *g, uint32_t layers, uint32_t cell, uint32_t size, uint32_t xy)
{
    int cx0 = PF8G_CMD_X(cell), cy0 = PF8G_CMD_Y(cell);
    int cw = PF8G_CMD_X(size), ch = PF8G_CMD_Y(size);
    int sx = PF8G_CMD_X(xy), sy = PF8G_CMD_Y(xy);
    // Only cells inside the map: at most 128 x 32, whatever the size.
    for (int j = max_int(0, -cy0); j < min_int(ch, PF8G_MAP_HEIGHT - cy0); j++) {
        for (int i = max_int(0, -cx0); i < min_int(cw, PF8G_MAP_WIDTH - cx0); i++) {
            int cx = cx0 + i, cy = cy0 + j;
            int n = g->vram[PF8G_MAP_BASE + cy * PF8G_MAP_WIDTH + cx];
            if (n == 0) continue;  // sprite 0 means an empty cell
            if (layers && !(g->vram[PF8G_FLAGS_BASE + n] & layers)) continue;
            draw_sprite(g, n, 1, 1, sx + i * 8, sy + j * 8, false, false);
        }
    }
}

// Font layout (PICO-8 custom font): 8 bytes per character at
// PF8G_FONT_BASE + 8 * code, one byte per row, bit 0 = leftmost pixel.
static void cmd_glyph(pf8ref *g, int col, uint32_t code, uint32_t xy)
{
    int x = PF8G_CMD_X(xy), y = PF8G_CMD_Y(xy);
    int base = PF8G_FONT_BASE + 8 * (int)(code & 0xFF);
    for (int row = 0; row < 8; row++) {
        uint8_t bits = g->vram[(base + row) & 0xFFFF];
        for (int px = 0; px < 8; px++)
            if ((bits >> px) & 1) plot(g, x + px, y + row, col);
    }
}

static void cmd_vram_write(pf8ref *g, const uint32_t *args, unsigned count)
{
    uint32_t addr = args[0], len = args[1];
    if (len > (count - 2) * 4) {
        g->errors++;
        return;
    }
    for (uint32_t i = 0; i < len; i++)
        g->vram[(addr + i) & 0xFFFF] = (uint8_t)(args[2 + i / 4] >> (8 * (i % 4)));
    g->stat_vram_bytes += len;
}

static void cmd_vram_read(pf8ref *g, uint32_t addr, uint32_t len)
{
    if (len > PF8G_VRAM_READ_MAX) {
        g->errors++;
        return;
    }
    for (uint32_t i = 0; i < len; i += 4) {
        uint32_t w = 0;
        for (uint32_t b = 0; b < 4 && i + b < len; b++)
            w |= (uint32_t)g->vram[(addr + i + b) & 0xFFFF] << (8 * b);
        if (g->rb_count == PF8REF_READBACK_WORDS) {
            g->errors++;
            return;
        }
        g->readback[(g->rb_head + g->rb_count) % PF8REF_READBACK_WORDS] = w;
        g->rb_count++;
    }
}

static void cmd_flip(pf8ref *g)
{
    memcpy(g->display, &g->vram[PF8G_SCREEN_BASE], sizeof g->display);
    memcpy(g->display_pal, g->screen_pal, sizeof g->display_pal);
    g->flips++;
}

// The argument count each opcode must have; -1 for "any" (VRAM_WRITE).
static int expected_args(uint32_t op)
{
    switch (op) {
    case PF8G_OP_RESET: case PF8G_OP_CLS: case PF8G_OP_SET_COLOR: case PF8G_OP_PAL:
    case PF8G_OP_PAL_RESET: case PF8G_OP_PALT: case PF8G_OP_FLIP:
        return 0;
    case PF8G_OP_CAMERA:
        return 1;
    case PF8G_OP_RECT: case PF8G_OP_RECTFILL: case PF8G_OP_SPR: case PF8G_OP_GLYPH:
    case PF8G_OP_VRAM_READ:
        return 2;
    case PF8G_OP_MAP:
        return 3;
    case PF8G_OP_VRAM_WRITE:
        return -1;
    default:
        return -2;  // unknown opcode
    }
}

static void execute(pf8ref *g)
{
    uint32_t h = g->header, op = PF8G_CMD_OP(h), flags = PF8G_CMD_FLAGS(h);
    const uint32_t *a = g->args;
    int want = expected_args(op);
    if (want == -2 || (want >= 0 && (unsigned)want != g->arg_count) ||
        (want == -1 && g->arg_count < 2)) {
        g->errors++;
        return;
    }
    g->stat_commands++;
    switch (op) {
    case PF8G_OP_RESET: reset_state(g); break;
    case PF8G_OP_CLS: cmd_cls(g, (int)(flags & 0x0F)); break;
    case PF8G_OP_CAMERA: g->camera_x = PF8G_CMD_X(a[0]); g->camera_y = PF8G_CMD_Y(a[0]); break;
    case PF8G_OP_SET_COLOR: g->pen = (int)(flags & 0x0F); break;
    case PF8G_OP_PAL:
        if (flags & 0x100) g->screen_pal[flags & 0x0F] = (uint8_t)((flags >> 4) & 0x0F);
        else g->draw_pal[flags & 0x0F] = (uint8_t)((flags >> 4) & 0x0F);
        break;
    case PF8G_OP_PAL_RESET: reset_palettes(g); break;
    case PF8G_OP_PALT: g->transparent = (uint16_t)flags; break;
    case PF8G_OP_RECT: cmd_rect(g, a[0], a[1], g->pen, false); break;
    case PF8G_OP_RECTFILL: cmd_rect(g, a[0], a[1], g->pen, true); break;
    case PF8G_OP_SPR: cmd_spr(g, flags, a[0], a[1]); break;
    case PF8G_OP_MAP: cmd_map(g, flags & 0xFF, a[0], a[1], a[2]); break;
    case PF8G_OP_GLYPH: cmd_glyph(g, g->pen, a[0], a[1]); break;
    case PF8G_OP_VRAM_WRITE: cmd_vram_write(g, a, g->arg_count); break;
    case PF8G_OP_VRAM_READ: cmd_vram_read(g, a[0], a[1]); break;
    case PF8G_OP_FLIP: cmd_flip(g); break;
    }
}

void pf8ref_write(pf8ref *g, uint32_t word)
{
    if (!g->have_header) {
        g->header = word;
        g->arg_count = 0;
        g->have_header = true;
    } else {
        g->args[g->arg_count++] = word;
    }
    if (g->arg_count == PF8G_CMD_COUNT(g->header)) {
        g->have_header = false;
        execute(g);
    }
}

bool pf8ref_read(pf8ref *g, uint32_t *word)
{
    if (g->rb_count == 0) return false;
    *word = g->readback[g->rb_head];
    g->rb_head = (g->rb_head + 1) % PF8REF_READBACK_WORDS;
    g->rb_count--;
    return true;
}

void pf8ref_frame(const pf8ref *g, uint8_t out[PF8G_SCREEN_W * PF8G_SCREEN_H])
{
    for (int y = 0; y < PF8G_SCREEN_H; y++)
        for (int x = 0; x < PF8G_SCREEN_W; x++)
            out[y * PF8G_SCREEN_W + x] = g->display_pal[get4(g->display, 0, x, y)];
}
