// pico-f8 SDK (pf8_): program structure, input, math and system calls.
// Reference: docs/api.md. Includes the GPU API (pf8g.h).
#ifndef PF8_H
#define PF8_H

#include <stdbool.h>
#include "pf8g.h"

#ifdef __cplusplus
extern "C" {
#endif

// Callbacks a game defines. Any it leaves out do nothing.
void pf8_init(void);    // once, after the cart's assets are uploaded
void pf8_update(void);  // 60 times a second
void pf8_draw(void);    // after each update; the runtime flips afterwards

// Buttons
#define PF8_LEFT 0
#define PF8_RIGHT 1
#define PF8_UP 2
#define PF8_DOWN 3
#define PF8_O 4
#define PF8_X 5

bool pf8_btn(int b, int player);
bool pf8_btnp(int b, int player);  // pressed this frame, with key repeat
int pf8_btn_mask(int player);

// Time and random numbers. Both are set only by the frame count and the
// seed, so a run replays exactly.
float pf8_time(void);  // seconds since the cart started (frames / 60)
int pf8_frame(void);   // frames since the cart started
float pf8_rnd(float max);  // uniform in [0, max)
int pf8_rnd_int(int max);  // uniform in [0, max)
void pf8_srand(unsigned seed);

// Math
float pf8_flr(float x);
float pf8_ceil(float x);
float pf8_abs(float x);
float pf8_sgn(float x);  // 1 for x >= 0, else -1
float pf8_min(float a, float b);
float pf8_max(float a, float b);
float pf8_mid(float a, float b, float c);

// System
int pf8_fps(void);
void pf8_printh(const char *s);  // debug text to the host console

#ifdef __cplusplus
}
#endif

#endif
