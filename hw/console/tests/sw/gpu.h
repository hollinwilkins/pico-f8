// Sending GPU commands from the console's test programs, straight through
// the registers (the SDK's own pf8g functions arrive in P3).
#ifndef GPU_H
#define GPU_H

#include "check.h"
#include "pf8g_cmd.h"

static inline void gpu_send(uint32_t w) { PF8_GPU_CMD = w; }

__attribute__((unused)) static void gpu_rectfill(int x0, int y0, int x1, int y1, int colour)
{
    gpu_send(PF8G_CMD_HEADER(PF8G_OP_SET_COLOR, 0, colour));
    gpu_send(PF8G_CMD_HEADER(PF8G_OP_RECTFILL, 2, 0));
    gpu_send(PF8G_CMD_XY(x0, y0));
    gpu_send(PF8G_CMD_XY(x1, y1));
}

__attribute__((unused)) static void gpu_flip(void) { gpu_send(PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0)); }

#endif
