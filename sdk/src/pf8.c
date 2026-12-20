// SDK core: start-up, the frame loop's per-frame step, input, time, random
// numbers and math. Plain C, shared by every runtime.
#include "pf8.h"
#include "pf8cart.h"
#include "pf8g_cmd.h"
#include "pf8_port.h"

// Default font in PICO-8's custom-font layout, generated from the CC-0 font
// image by tools/pf8asset. Uploaded to PF8G_FONT_BASE at start-up.
extern const uint8_t pf8_font_data[2048];

// Games define these; any they leave out do nothing.
__attribute__((weak)) void pf8_init(void) {}
__attribute__((weak)) void pf8_update(void) {}
__attribute__((weak)) void pf8_draw(void) {}

// ---- time and input ------------------------------------------------------

#define PLAYERS 8
#define BUTTONS 6

// btnp repeat at 60 fps: first press, then after 30 frames, then every 8
// (PICO-8's 15 and 4 at 30 fps; docs/research/r1-pico8-behaviour.md).
#define REPEAT_DELAY 30
#define REPEAT_EVERY 8

static int frame_count;
static int held[PLAYERS][BUTTONS];  // frames each button has been held

static void read_buttons(void)
{
    for (int p = 0; p < PLAYERS; p++) {
        int bits = pf8_port_buttons(p);
        for (int b = 0; b < BUTTONS; b++)
            held[p][b] = (bits >> b) & 1 ? held[p][b] + 1 : 0;
    }
}

static bool valid(int b, int player)
{
    return b >= 0 && b < BUTTONS && player >= 0 && player < PLAYERS;
}

bool pf8_btn(int b, int player) { return valid(b, player) && held[player][b] > 0; }

bool pf8_btnp(int b, int player)
{
    if (!valid(b, player)) return false;
    int n = held[player][b];
    return n == 1 || (n > REPEAT_DELAY && (n - REPEAT_DELAY - 1) % REPEAT_EVERY == 0);
}

int pf8_btn_mask(int player)
{
    int mask = 0;
    for (int b = 0; b < BUTTONS; b++)
        if (pf8_btn(b, player)) mask |= 1 << b;
    return mask;
}

int pf8_frame(void) { return frame_count; }
float pf8_time(void) { return (float)frame_count / 60.0f; }
int pf8_fps(void) { return 60; }

// ---- random numbers: xorshift32 ------------------------------------------

static uint32_t rng_state = 1;

void pf8_srand(unsigned seed) { rng_state = seed ? (uint32_t)seed : 1u; }

static uint32_t next_random(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

float pf8_rnd(float max)
{
    // 24 random bits give a float in [0, 1) with no rounding.
    return (float)(next_random() >> 8) * (1.0f / 16777216.0f) * max;
}

int pf8_rnd_int(int max) { return max > 0 ? (int)(next_random() % (uint32_t)max) : 0; }

// ---- math ------------------------------------------------------------------

float pf8_flr(float x)
{
    float t = (float)(int)x;  // truncates toward zero
    return t > x ? t - 1.0f : t;
}

float pf8_ceil(float x) { return -pf8_flr(-x); }
float pf8_abs(float x) { return x < 0 ? -x : x; }
float pf8_sgn(float x) { return x < 0 ? -1.0f : 1.0f; }
float pf8_min(float a, float b) { return a < b ? a : b; }
float pf8_max(float a, float b) { return a > b ? a : b; }

float pf8_mid(float a, float b, float c)
{
    return pf8_max(pf8_min(a, b), pf8_min(pf8_max(a, b), c));
}

void pf8_printh(const char *s) { pf8_port_print(s); }

// ---- runtime hooks ---------------------------------------------------------

void pf8__startup(unsigned seed)
{
    frame_count = 0;
    for (int p = 0; p < PLAYERS; p++)
        for (int b = 0; b < BUTTONS; b++) held[p][b] = 0;
    pf8_srand(seed);

    pf8g_reset();
    pf8g_vram_write(PF8G_FONT_BASE, pf8_font_data, sizeof pf8_font_data);
    const pf8_assets *a = pf8_port_assets();
    if (a && a->gfx) pf8g_vram_write(PF8G_SPRITE_BASE, a->gfx, a->gfx_len);
    if (a && a->map) pf8g_vram_write(PF8G_MAP_BASE, a->map, a->map_len);
    if (a && a->flags) pf8g_vram_write(PF8G_FLAGS_BASE, a->flags, a->flags_len);
    pf8_init();
}

// Sizes of the asset areas in VRAM (pf8g_cmd.h's layout).
#define GFX_MAX (PF8G_MAP_BASE - PF8G_SPRITE_BASE)    // 8 KB
#define MAP_MAX (PF8G_FLAGS_BASE - PF8G_MAP_BASE)     // 4 KB: 32 rows of 128
#define FLAGS_MAX 256

static const uint8_t *asset(const uint8_t *cart, uint32_t type, int max, int *len)
{
    uint32_t size = 0;
    const uint8_t *p = pf8cart_find(cart, type, &size);
    *len = p ? (size < (uint32_t)max ? (int)size : max) : 0;
    return p;
}

void pf8__assets_from_cart(const uint8_t *cart, pf8_assets *out)
{
    out->gfx = asset(cart, PF8CART_GFX, GFX_MAX, &out->gfx_len);
    out->map = asset(cart, PF8CART_MAP, MAP_MAX, &out->map_len);
    out->flags = asset(cart, PF8CART_FLAGS, FLAGS_MAX, &out->flags_len);
}

void pf8__frame(void)
{
    read_buttons();
    pf8_update();
    pf8_draw();
    pf8g_flip();
    frame_count++;
}
