// Tests for the SDK's own logic: command packing, btnp key repeat, random
// numbers and math. A fake port records the words the SDK sends.
#include <stdio.h>
#include <string.h>

#include "pf8.h"
#include "pf8_port.h"
#include "pf8g_cmd.h"

static int failures;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            failures++;                                                      \
        }                                                                    \
    } while (0)

// ---- fake port -------------------------------------------------------------

static uint32_t sent[4096];
static int sent_count, buttons;

void pf8_port_gpu_write(uint32_t word)
{
    if (sent_count < 4096) sent[sent_count++] = word;
}
uint32_t pf8_port_gpu_read(void) { return 0x2A; }
int pf8_port_buttons(int player) { return player == 0 ? buttons : 0; }
void pf8_port_print(const char *s) { (void)s; }
const pf8_assets *pf8_port_assets(void) { return NULL; }

// ---- tests -------------------------------------------------------------------

static void test_packing(void)
{
    sent_count = 0;
    pf8g_rectfill(-1, 2, 300, -400);
    CHECK(sent_count == 3);
    CHECK(sent[0] == PF8G_CMD_HEADER(PF8G_OP_RECTFILL, 2, 0));
    CHECK(PF8G_CMD_X(sent[1]) == -1 && PF8G_CMD_Y(sent[1]) == 2);
    CHECK(PF8G_CMD_X(sent[2]) == 300 && PF8G_CMD_Y(sent[2]) == -400);

    sent_count = 0;
    pf8g_set_color(9);
    CHECK(sent_count == 1 && sent[0] == PF8G_CMD_HEADER(PF8G_OP_SET_COLOR, 0, 9));

    sent_count = 0;
    pf8g_spr(&(pf8g_spr_desc){.n = 33, .x = 5, .y = 6, .flip_y = true});
    CHECK(sent[0] == PF8G_CMD_HEADER(PF8G_OP_SPR, 2, 2) && sent[1] == (33u | 1u << 8 | 1u << 16));

    // A 2000-byte upload is split into commands of at most 255 arguments.
    static uint8_t big[2000];
    sent_count = 0;
    pf8g_vram_write(0x100, big, sizeof big);
    CHECK(PF8G_CMD_COUNT(sent[0]) == 255 && sent[1] == 0x100 && sent[2] == 1012);
    int second = 1 + 255;
    CHECK(sent[second + 1] == 0x100 + 1012 && sent[second + 2] == 2000 - 1012);

    // print: one GLYPH per character; returns the right edge.
    sent_count = 0;
    int right = pf8g_print("ab\ncd", 10, 20);
    CHECK(right == 18 && sent_count == 4 * 3);
    CHECK(PF8G_CMD_X(sent[11]) == 14 && PF8G_CMD_Y(sent[11]) == 26);

    // palt changes one bit of the mask the SDK remembers.
    sent_count = 0;
    pf8g_palt(3, true);
    CHECK(PF8G_CMD_FLAGS(sent[0]) == (0x8000u | (0x8000u >> 3)));
    pf8g_pal_reset();
    sent_count = 0;
    pf8g_palt(0, false);
    CHECK(PF8G_CMD_FLAGS(sent[0]) == 0);

    // Reads return the read-back word's low byte.
    CHECK(pf8g_mget(3, 4) == 0x2A);
    CHECK(pf8g_mget(-1, 4) == 0 && pf8g_mget(200, 0) == 0);
}

static void test_btnp(void)
{
    pf8__startup(1);
    // Hold LEFT for 60 frames: btnp fires on frames 1, 31, 39, 47, 55.
    int fired[64], n = 0;
    buttons = 1 << PF8_LEFT;
    for (int f = 1; f <= 60; f++) {
        pf8__frame();
        if (pf8_btnp(PF8_LEFT, 0)) fired[n++] = f;
        CHECK(pf8_btn(PF8_LEFT, 0));
    }
    int want[] = {1, 31, 39, 47, 55};
    CHECK(n == 5 && !memcmp(fired, want, sizeof want));
    buttons = 0;
    pf8__frame();
    CHECK(!pf8_btn(PF8_LEFT, 0) && !pf8_btnp(PF8_LEFT, 0));
    CHECK(pf8_frame() == 61);
}

static void test_random(void)
{
    pf8_srand(42);
    float a = pf8_rnd(10.0f);
    int b = pf8_rnd_int(6);
    pf8_srand(42);
    CHECK(pf8_rnd(10.0f) == a && pf8_rnd_int(6) == b);  // same seed, same numbers
    for (int i = 0; i < 1000; i++) {
        float r = pf8_rnd(1.0f);
        int k = pf8_rnd_int(3);
        CHECK(r >= 0.0f && r < 1.0f && k >= 0 && k < 3);
    }
}

static void test_math(void)
{
    CHECK(pf8_flr(1.5f) == 1.0f && pf8_flr(-1.5f) == -2.0f && pf8_flr(-2.0f) == -2.0f);
    CHECK(pf8_ceil(1.25f) == 2.0f && pf8_ceil(-1.25f) == -1.0f);
    CHECK(pf8_sgn(0.0f) == 1.0f && pf8_sgn(-3.0f) == -1.0f);
    CHECK(pf8_mid(5.0f, 1.0f, 3.0f) == 3.0f && pf8_mid(1.0f, 9.0f, 4.0f) == 4.0f);
    CHECK(pf8_abs(-2.5f) == 2.5f && pf8_min(1, 2) == 1 && pf8_max(1, 2) == 2);
}

int main(void)
{
    struct { const char *name; void (*fn)(void); } tests[] = {
        {"packing", test_packing}, {"btnp", test_btnp}, {"random", test_random}, {"math", test_math},
    };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        int before = failures;
        tests[i].fn();
        printf("%s %s\n", failures == before ? "ok  " : "FAIL", tests[i].name);
    }
    return failures ? 1 : 0;
}
