// The desktop window: a GLFW window drawn with WebGPU.
#ifndef PF8_WINDOW_H
#define PF8_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

bool pf8w_open(const char *title, int scale);  // scale: window size in 128-pixel steps
bool pf8w_poll(void);                          // handle events; false once closed
int pf8w_buttons(void);                        // player 0 button bits from the keyboard
double pf8w_time(void);                        // seconds since the window opened
void pf8w_show(const uint8_t frame[128 * 128]);  // colour indices, row by row
void pf8w_close(void);

#endif
