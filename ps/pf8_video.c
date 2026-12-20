// pf8-video: the board design's screen and registers, by hand (milestone 4).
// Run as root on the KV260 with the board design loaded
// (sudo xmutil loadapp pf8). docs/video-hardware.md explains it.
//
//   pf8-video [status]      the registers, and whether the screen is live
//   pf8-video live          turn video on and show it on the screen
//   pf8-video restore       back to Linux's console
//   pf8-video watch [s]     the counters twice a second, for s seconds (default
//                           10); switches to live video again if the display
//                           driver takes the screen back meanwhile
//   pf8-video reset         hold the GPU in reset for a moment: a black screen
//   pf8-video on | off      video on or off (black) without touching the screen
//   pf8-video cmd W...      send command words (hex) to the GPU
//   pf8-video bars          draw PICO-8's 16 colours as bars, and show them
//   pf8-video dp            the DisplayPort controller registers `live` changes
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pf8_board.h"
#include "pf8g_cmd.h"

static void usage(void)
{
    fputs("usage: pf8-video [status | live | restore | watch [s] | reset | on | off | cmd W... | bars | dp]\n",
          stderr);
    exit(2);
}

static void status(volatile uint32_t *r)
{
    uint32_t c = pf8b_rd(r, PF8B_CONTROL), s = pf8b_rd(r, PF8B_STATUS);
    printf("ID            0x%08x\n", pf8b_rd(r, PF8B_ID));
    printf("CYCLES        %u\n", pf8b_rd(r, PF8B_CYCLES));
    printf("CONTROL       0x%08x  video %s%s\n", c, c & PF8B_CONTROL_VIDEO_ON ? "on" : "off",
           c & PF8B_CONTROL_GPU_RESET ? ", GPU held in reset" : "");
    printf("STATUS        0x%08x  pixel clock %s, GPU %s%s\n", s, s & PF8B_STATUS_LOCKED ? "locked" : "NOT LOCKED",
           s & PF8B_STATUS_IDLE ? "idle" : "busy", s & PF8B_STATUS_RB ? ", read-back word waiting" : "");
    printf("VIDEO_FRAMES  %u\n", pf8b_rd(r, PF8B_VIDEO_FRAMES));
    printf("GPU_FLIPS     %u\n", pf8b_rd(r, PF8B_GPU_FLIPS));
    printf("GPU_SHOWN     %u\n", pf8b_rd(r, PF8B_GPU_SHOWN));
    printf("GPU_ERRORS    %u\n", pf8b_rd(r, PF8B_GPU_ERRORS));
    printf("GPU_FREE      %u\n", pf8b_rd(r, PF8B_GPU_FREE));
    printf("GPU_DROPPED   %u\n", pf8b_rd(r, PF8B_GPU_DROPPED));
    printf("screen        %s\n", pf8b_is_live() ? "live video" : "Linux's console");
}

// Twice a second: the counters, and the video frame rate measured against
// the 100 MHz clock. If the screen was switched to live video and Linux's
// driver has since taken it back (it re-enables the screen after blanking
// it, R8 section 9), the switch is made again.
static void watch(volatile uint32_t *r, double seconds)
{
    uint32_t f0 = pf8b_rd(r, PF8B_VIDEO_FRAMES), c0 = pf8b_rd(r, PF8B_CYCLES);
    double start = pf8b_now();
    while (pf8b_now() - start < seconds) {
        usleep(500000);
        uint32_t f = pf8b_rd(r, PF8B_VIDEO_FRAMES), c = pf8b_rd(r, PF8B_CYCLES);
        double fps = (c != c0) ? (f - f0) * 100e6 / (uint32_t)(c - c0) : 0;
        printf("%7.1f s  frames %u (%.2f/s)  flips %u  shown %u  errors %u  locked %d  screen %s\n", pf8b_now() - start, f,
               fps, pf8b_rd(r, PF8B_GPU_FLIPS), pf8b_rd(r, PF8B_GPU_SHOWN), pf8b_rd(r, PF8B_GPU_ERRORS),
               pf8b_rd(r, PF8B_STATUS) & PF8B_STATUS_LOCKED, pf8b_is_live() ? "live" : "console");
        fflush(stdout);
        f0 = f, c0 = c;
        if (pf8b_went_live() && !pf8b_still_ours()) {
            puts("the display driver changed the controller's settings: switching to live video again");
            pf8b_live();
        }
    }
}

// PICO-8's 16 colours as 16 bars, 8 pixels wide, left to right, with a
// white frame round the screen: enough to check colours and the edges.
static void bars(volatile uint32_t *r)
{
    uint32_t w[2 + 16 * 4 + 5];   // RESET, CLS; 16 bars; the frame; FLIP
    size_t n = 0;
    w[n++] = PF8G_CMD_HEADER(PF8G_OP_RESET, 0, 0);
    w[n++] = PF8G_CMD_HEADER(PF8G_OP_CLS, 0, 0);
    for (int c = 0; c < 16; c++) {
        w[n++] = PF8G_CMD_HEADER(PF8G_OP_SET_COLOR, 0, c);
        w[n++] = PF8G_CMD_HEADER(PF8G_OP_RECTFILL, 2, 0);
        w[n++] = PF8G_CMD_XY(8 * c, 0);
        w[n++] = PF8G_CMD_XY(8 * c + 7, 127);
    }
    w[n++] = PF8G_CMD_HEADER(PF8G_OP_SET_COLOR, 0, 7);
    w[n++] = PF8G_CMD_HEADER(PF8G_OP_RECT, 2, 0);
    w[n++] = PF8G_CMD_XY(0, 0);
    w[n++] = PF8G_CMD_XY(127, 127);
    w[n++] = PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0);
    pf8b_send(r, w, n);
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "status";
    if (!strcmp(cmd, "dp")) {
        pf8b_show_dp();
        return 0;
    }
    if (!strcmp(cmd, "restore")) return pf8b_restore() ? 0 : 1;

    volatile uint32_t *r = pf8b_open();
    uint32_t c = pf8b_rd(r, PF8B_CONTROL);
    if (!strcmp(cmd, "status")) {
        status(r);
    } else if (!strcmp(cmd, "live")) {
        if (!(pf8b_rd(r, PF8B_STATUS) & PF8B_STATUS_LOCKED)) {
            fputs("pf8-video: the pixel clock is not locked: no video to show\n", stderr);
            return 1;
        }
        pf8b_wr(r, PF8B_CONTROL, c | PF8B_CONTROL_VIDEO_ON);
        if (!pf8b_live()) return 1;
        puts("live video");
    } else if (!strcmp(cmd, "watch")) {
        watch(r, argc > 2 ? atof(argv[2]) : 10);
    } else if (!strcmp(cmd, "reset")) {
        pf8b_gpu_reset(r);
    } else if (!strcmp(cmd, "on") || !strcmp(cmd, "off")) {
        pf8b_wr(r, PF8B_CONTROL, cmd[1] == 'n' ? c | PF8B_CONTROL_VIDEO_ON : c & ~PF8B_CONTROL_VIDEO_ON);
    } else if (!strcmp(cmd, "cmd") && argc > 2) {
        for (int i = 2; i < argc; i++) {
            char *end;
            uint32_t w = (uint32_t)strtoul(argv[i], &end, 16);
            if (*end) usage();
            pf8b_send(r, &w, 1);
        }
        usleep(1000);
        printf("flips %u, errors %u, dropped %u\n", pf8b_rd(r, PF8B_GPU_FLIPS), pf8b_rd(r, PF8B_GPU_ERRORS),
               pf8b_rd(r, PF8B_GPU_DROPPED));
    } else if (!strcmp(cmd, "bars")) {
        bars(r);
    } else {
        usage();
    }
    return 0;
}
