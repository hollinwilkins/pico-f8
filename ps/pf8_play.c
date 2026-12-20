// pf8-play: play a recorded game on the board design, one frame per video
// frame, 60 a second (milestone 4). Run as root on the KV260 with the board
// design loaded (sudo xmutil loadapp pf8). docs/video-hardware.md explains
// it.
//
//   pf8-play [-n frames] [--hold s] [--restore] <trace>
//
//   trace       32-bit little-endian GPU command words, as the console's
//               test bench records them (game.trace)
//   -n frames   play only the first this many frames, then stop with the
//               last of them on the screen
//   --hold s    wait s seconds at the end (the picture stays)
//   --restore   then put Linux's console back on the screen
//
// It resets the GPU, turns video on and switches the screen to live video,
// then for each frame:
//   1. waits until the frame before is on the screen (GPU_SHOWN): the
//      display buffer has one back bank, so a FLIP sent sooner would
//      overwrite a finished frame before anyone saw it;
//   2. sends the frame's words, never more than GPU_FREE has room for;
//   3. waits for the GPU to finish it (GPU_FLIPS);
//   4. waits for it to reach the screen, and notes on which video frame
//      (VIDEO_FRAMES). Each frame should arrive one video frame after the
//      one before; one that arrives later is late (the frame before stayed
//      up longer than 1/60 s).
// At the end it prints how many frames were late and how long the GPU took.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pf8_board.h"
#include "pf8g_cmd.h"

static void usage(void)
{
    fputs("usage: pf8-play [-n frames] [--hold s] [--restore] <trace>\n", stderr);
    exit(2);
}

static uint32_t *load(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(1);
    }
    size_t cap = 1 << 16;
    uint32_t *w = malloc(cap * 4);
    *n = 0;
    unsigned char b[4];
    while (fread(b, 1, 4, f) == 4) {
        if (*n == cap) w = realloc(w, (cap *= 2) * 4);
        if (!w) exit(1);
        w[(*n)++] = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
    }
    fclose(f);
    return w;
}

// Wait until the register reads at least `want` (counters only go up).
// Gives up after 2 s: the GPU or video has stopped.
static uint32_t wait_for(volatile uint32_t *r, unsigned off, uint32_t want, const char *what, long frame)
{
    double start = pf8b_now();
    for (;;) {
        uint32_t v = pf8b_rd(r, off);
        if ((int32_t)(v - want) >= 0) return v;
        if (pf8b_now() - start > 2.0) {
            fprintf(stderr, "pf8-play: frame %ld: %s never came (register reads %u, waiting for %u)\n", frame,
                    what, v, want);
            exit(1);
        }
    }
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    long max_frames = -1;
    double hold = 0;
    int restore = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-n") && i + 1 < argc) max_frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--hold") && i + 1 < argc) hold = atof(argv[++i]);
        else if (!strcmp(argv[i], "--restore")) restore = 1;
        else if (!path && argv[i][0] != '-') path = argv[i];
        else usage();
    }
    if (!path) usage();

    size_t n;
    uint32_t *w = load(path, &n);
    // Where each frame ends: just after its FLIP.
    size_t *ends = malloc((n + 1) * sizeof *ends);
    long frames = 0;
    for (size_t i = 0; i < n;) {
        size_t len = 1 + PF8G_CMD_COUNT(w[i]);
        if (i + len > n) break;
        int flip = PF8G_CMD_OP(w[i]) == PF8G_OP_FLIP && PF8G_CMD_COUNT(w[i]) == 0;
        i += len;
        if (flip) ends[frames++] = i;
    }
    if (max_frames >= 0 && frames > max_frames) frames = max_frames;
    if (!frames) {
        fprintf(stderr, "pf8-play: %s has no frames\n", path);
        return 1;
    }

    volatile uint32_t *r = pf8b_open();
    if (!(pf8b_rd(r, PF8B_STATUS) & PF8B_STATUS_LOCKED)) {
        fputs("pf8-play: the pixel clock is not locked\n", stderr);
        return 1;
    }
    pf8b_wr(r, PF8B_CONTROL, PF8B_CONTROL_VIDEO_ON);
    pf8b_gpu_reset(r);
    if (!pf8b_is_live() && !pf8b_live()) return 1;
    uint32_t dropped0 = pf8b_rd(r, PF8B_GPU_DROPPED);

    long late = 0, missed = 0, worst_frame = 0;
    double gpu_total = 0, gpu_worst = 0;
    uint32_t first_vf = 0, prev_vf = 0, first_c = 0, last_c = 0;
    double t_start = pf8b_now();
    size_t from = 0;
    for (long k = 0; k < frames; k++) {
        wait_for(r, PF8B_GPU_SHOWN, (uint32_t)k, "the frame before on screen", k);
        uint32_t c0 = pf8b_rd(r, PF8B_CYCLES);
        pf8b_send(r, w + from, ends[k] - from);
        from = ends[k];
        wait_for(r, PF8B_GPU_FLIPS, (uint32_t)k + 1, "the GPU finishing the frame", k);
        double ms = (uint32_t)(pf8b_rd(r, PF8B_CYCLES) - c0) / 100e3;
        gpu_total += ms;
        if (ms > gpu_worst) gpu_worst = ms, worst_frame = k;
        wait_for(r, PF8B_GPU_SHOWN, (uint32_t)k + 1, "the frame on screen", k);
        uint32_t vf = pf8b_rd(r, PF8B_VIDEO_FRAMES);
        last_c = pf8b_rd(r, PF8B_CYCLES);
        if (k == 0) {
            first_vf = vf;
            first_c = last_c;
        } else if (vf - prev_vf > 1) {
            late++;
            missed += vf - prev_vf - 1;
        }
        prev_vf = vf;
    }
    double secs = pf8b_now() - t_start;
    uint32_t video = prev_vf - first_vf;
    // The rate from the first frame on screen to the last, timed by the
    // 100 MHz clock (CYCLES wraps after 42.9 s; a game this long is timed
    // by the ARM side's clock instead).
    double span = secs < 40 ? (uint32_t)(last_c - first_c) / 100e6 : secs;
    printf("%ld frames in %.2f s: %u video frames from the first to the last, %.2f game frames a second\n",
           frames, secs, video, frames > 1 ? (frames - 1) / span : 0.0);
    printf("late frames: %ld (%ld video frames without a new frame)\n", late, missed);
    printf("GPU time per frame, from the first word sent to FLIP done: mean %.3f ms, worst %.3f ms (frame %ld)\n",
           gpu_total / frames, gpu_worst, worst_frame);
    printf("GPU errors %u, words dropped %u\n", pf8b_rd(r, PF8B_GPU_ERRORS),
           pf8b_rd(r, PF8B_GPU_DROPPED) - dropped0);
    if (hold > 0) usleep((useconds_t)(hold * 1e6));
    if (restore && !pf8b_restore()) return 1;
    return late || pf8b_rd(r, PF8B_GPU_DROPPED) != dropped0 ? 3 : 0;
}
