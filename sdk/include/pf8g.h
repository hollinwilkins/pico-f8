// pico-f8 GPU API (pf8g_): drawing, draw state, video memory and frames.
// Reference: docs/gpu-api.md. Milestone 1 implements the subset listed in
// docs/planning/milestone1.md, Appendix A.
#ifndef PF8G_H
#define PF8G_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Pass as a colour to use the current draw colour (set by pf8g_color).
#define PF8G_PEN (-1)

// Which palette pf8g_pal changes.
#define PF8G_PAL_DRAW 0    // recolours pixels as they are drawn
#define PF8G_PAL_SCREEN 1  // recolours the whole screen when it is shown

// Descriptor for pf8g_spr. Zero fields take the default noted.
typedef struct pf8g_spr_desc {
    int n;          // sprite number, 0-255
    int x, y;       // screen position of the top-left pixel
    int w, h;       // size in sprites; 0 means 1
    bool flip_x, flip_y;
} pf8g_spr_desc;

// Descriptor for pf8g_map. Zero sizes mean "to the map edge".
typedef struct pf8g_map_desc {
    int cel_x, cel_y;  // first map cell
    int sx, sy;        // screen position
    int cel_w, cel_h;  // size in cells; 0 means to the map edge
    int layers;        // sprite-flag mask; 0 draws every cell
} pf8g_map_desc;

// Frames
void pf8g_flip(void);  // the runtime calls this after pf8_draw

// Draw state
void pf8g_cls(int col);
void pf8g_camera(int x, int y);
void pf8g_color(int col);
void pf8g_pal(int c0, int c1, int which);
void pf8g_pal_reset(void);
void pf8g_palt(int col, bool transparent);
void pf8g_palt_mask(int mask);  // bit 15 = colour 0, bit 0 = colour 15

// Primitives (corners inclusive, either order)
void pf8g_rect(int x0, int y0, int x1, int y1, int col);
void pf8g_rectfill(int x0, int y0, int x1, int y1, int col);

// Sprites and map
void pf8g_spr(const pf8g_spr_desc *d);
void pf8g_map(const pf8g_map_desc *d);
int pf8g_mget(int x, int y);
int pf8g_fget(int n);
bool pf8g_fget_bit(int n, int bit);

// Text. Returns the x just past the right-most character drawn.
int pf8g_print(const char *s, int x, int y, int col);

// Video memory
void pf8g_vram_write(int dst, const void *src, int len);
void pf8g_vram_read(void *dst, int src, int len);
void pf8g_reset(void);

#ifdef __cplusplus
}
#endif

#endif
