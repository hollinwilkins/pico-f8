// What the ARM side's programs share: see pf8_board.h.
#include "pf8_board.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static void die(const char *what)
{
    fprintf(stderr, "pf8: %s\n", what);
    exit(1);
}

// ---- the board design's registers, through UIO --------------------------------
// The overlay (hw/board/fpga/pf8.dts) makes a node "pf8@a0000000" with
// compatible "generic-uio"; Linux names the UIO device after the node, so
// /sys/class/uio/uioN/name reads "pf8". Mapping /dev/uioN at offset 0 gives
// the node's first (only) memory range.
volatile uint32_t *pf8b_open(void)
{
    DIR *d = opendir("/sys/class/uio");
    if (!d) die("no /sys/class/uio: is the board design loaded? (sudo xmutil loadapp pf8)");
    struct dirent *e;
    int found = -1;
    while ((e = readdir(d)) && found < 0) {
        int n;
        if (sscanf(e->d_name, "uio%d", &n) != 1) continue;
        char path[64], name[32] = "";
        snprintf(path, sizeof path, "/sys/class/uio/uio%d/name", n);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        if (fgets(name, sizeof name, f)) name[strcspn(name, "\n")] = 0;
        fclose(f);
        if (!strcmp(name, "pf8")) found = n;
    }
    closedir(d);
    if (found < 0) die("no UIO device named pf8: is the board design loaded? (sudo xmutil loadapp pf8)");
    char dev[32];
    snprintf(dev, sizeof dev, "/dev/uio%d", found);
    int fd = open(dev, O_RDWR | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "pf8: %s: %s (run as root)\n", dev, strerror(errno));
        exit(1);
    }
    void *p = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) die("could not map the registers");
    volatile uint32_t *r = p;
    uint32_t id = pf8b_rd(r, PF8B_ID);
    if (id != PF8B_ID_VALUE) {
        fprintf(stderr, "pf8: ID reads 0x%08x, not 0x%08x: another design is loaded\n", id, PF8B_ID_VALUE);
        exit(1);
    }
    return r;
}

void pf8b_gpu_reset(volatile uint32_t *r)
{
    uint32_t c = pf8b_rd(r, PF8B_CONTROL);
    pf8b_wr(r, PF8B_CONTROL, c | PF8B_CONTROL_GPU_RESET);
    (void)pf8b_rd(r, PF8B_CONTROL);   // the write has arrived once a read returns
    pf8b_wr(r, PF8B_CONTROL, c & ~PF8B_CONTROL_GPU_RESET);
    (void)pf8b_rd(r, PF8B_CONTROL);
}

void pf8b_send(volatile uint32_t *r, const uint32_t *w, size_t n)
{
    while (n) {
        uint32_t free = pf8b_rd(r, PF8B_GPU_FREE);
        if (pf8b_rd(r, PF8B_STATUS) & PF8B_STATUS_RB) (void)pf8b_rd(r, PF8B_GPU_RB);
        for (; free && n; free--, n--) pf8b_wr(r, PF8B_GPU_CMD, *w++);
    }
}

double pf8b_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

// ---- the DisplayPort controller ------------------------------------------------
// Its blender at 0xFD4A_A000 and audio/video buffer manager at 0xFD4A_B000,
// through /dev/mem. The sequence copies what the board's own driver does
// when a PL design drives the live input (zynqmp_disp.c,
// zynqmp_disp_bridge_enable and what it calls): R8 section 8.
#define BLEND 0xFD4AA000u
#define AVBUF 0xFD4AB000u
#define SAVE_FILE "/run/pf8-video.saved"
// Left by pf8b_live when it switches again after the display driver took
// the screen back: from then on only restarting the driver brings the
// console back (M4-I3), even though the settings are ours again.
#define DRIVER_FILE "/run/pf8-video.driver-changed"

struct dp_reg {
    const char *name;
    unsigned block, off;
};

static const struct dp_reg dp_regs[] = {
    {"V_BLEND_SET_GLOBAL_ALPHA", BLEND, 0x0C},
    {"V_BLEND_LAYER0_CONTROL", BLEND, 0x18},
    {"V_BLEND_IN1CSC_COEFF0", BLEND, 0x44},
    {"V_BLEND_IN1CSC_COEFF1", BLEND, 0x48},
    {"V_BLEND_IN1CSC_COEFF2", BLEND, 0x4C},
    {"V_BLEND_IN1CSC_COEFF3", BLEND, 0x50},
    {"V_BLEND_IN1CSC_COEFF4", BLEND, 0x54},
    {"V_BLEND_IN1CSC_COEFF5", BLEND, 0x58},
    {"V_BLEND_IN1CSC_COEFF6", BLEND, 0x5C},
    {"V_BLEND_IN1CSC_COEFF7", BLEND, 0x60},
    {"V_BLEND_IN1CSC_COEFF8", BLEND, 0x64},
    {"V_BLEND_IN1CSC_OFFSET0", BLEND, 0x68},
    {"V_BLEND_IN1CSC_OFFSET1", BLEND, 0x6C},
    {"V_BLEND_IN1CSC_OFFSET2", BLEND, 0x70},
    {"AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT", AVBUF, 0x70},
    {"AV_BUF_AUD_VID_CLK_SOURCE", AVBUF, 0x120},
    {"AV_BUF_SRST_REG", AVBUF, 0x124},
    {"AV_BUF_LIVE_VID_COMP0_SF", AVBUF, 0x218},
    {"AV_BUF_LIVE_VID_COMP1_SF", AVBUF, 0x21C},
    {"AV_BUF_LIVE_VID_COMP2_SF", AVBUF, 0x220},
    {"AV_BUF_LIVE_VID_CONFIG", AVBUF, 0x224},
};
#define N_DP_REGS (sizeof dp_regs / sizeof dp_regs[0])

static volatile uint32_t *blend, *avbuf;

static void dp_map(void)
{
    if (blend) return;
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "pf8: /dev/mem: %s (run as root)\n", strerror(errno));
        exit(1);
    }
    void *b = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BLEND);
    void *a = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, AVBUF);
    close(fd);
    if (b == MAP_FAILED || a == MAP_FAILED) die("could not map the DisplayPort controller");
    blend = b;
    avbuf = a;
}

static uint32_t dp_rd(unsigned block, unsigned off)
{
    dp_map();
    return (block == BLEND ? blend : avbuf)[off / 4];
}

static void dp_wr(unsigned block, unsigned off, uint32_t v)
{
    dp_map();
    (block == BLEND ? blend : avbuf)[off / 4] = v;
}

void pf8b_show_dp(void)
{
    for (size_t i = 0; i < N_DP_REGS; i++)
        printf("%-34s 0x%08x\n", dp_regs[i].name, dp_rd(dp_regs[i].block, dp_regs[i].off));
}

// Live video is on when the video clock and timing come from the PL
// (AV_BUF_AUD_VID_CLK_SOURCE bits 0 and 2 clear) and stream 1 is the live
// input (AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT bits 1:0 = 0).
bool pf8b_is_live(void)
{
    return (dp_rd(AVBUF, 0x120) & 5) == 0 && (dp_rd(AVBUF, 0x70) & 3) == 0;
}

bool pf8b_went_live(void)
{
    return access(SAVE_FILE, F_OK) == 0;
}

bool pf8b_live(void)
{
    // Keep the first saved state: it is Linux's own. A second `live` (or a
    // `live` after Linux's driver has put the console back by itself, R8-I3)
    // must not save the live settings over it.
    if (access(SAVE_FILE, F_OK) == 0 && !pf8b_still_ours()) {
        FILE *m = fopen(DRIVER_FILE, "w");
        if (m) fclose(m);
    }
    if (access(SAVE_FILE, F_OK) != 0) {
        FILE *f = fopen(SAVE_FILE, "w");
        if (!f) {
            fprintf(stderr, "pf8: %s: %s\n", SAVE_FILE, strerror(errno));
            return false;
        }
        for (size_t i = 0; i < N_DP_REGS; i++)
            fprintf(f, "%s 0x%08x\n", dp_regs[i].name, dp_rd(dp_regs[i].block, dp_regs[i].off));
        fclose(f);
    }
    dp_wr(AVBUF, 0x124, 0x2);                          // hold the video pipe in reset
    dp_wr(AVBUF, 0x120, dp_rd(AVBUF, 0x120) & ~5u);    // video clock and timing from the PL
    dp_wr(AVBUF, 0x224, 0x1);                          // live video: RGB, 8 bits a colour
    for (unsigned i = 0; i < 3; i++)
        dp_wr(AVBUF, 0x218 + 4 * i, 0x10101);          // 8-bit scaling factors
    dp_wr(BLEND, 0x18, 0x2);                           // the video layer is RGB
    for (unsigned i = 0; i < 9; i++)
        dp_wr(BLEND, 0x44 + 4 * i, (i == 0 || i == 4 || i == 8) ? 0x1000 : 0);   // identity colour matrix
    for (unsigned i = 0; i < 3; i++)
        dp_wr(BLEND, 0x68 + 4 * i, 0);
    dp_wr(BLEND, 0x0C, 0x1);                           // global alpha on, 0: all video, no graphics
    dp_wr(AVBUF, 0x70, (dp_rd(AVBUF, 0x70) & ~0xFu) | (3u << 2));   // stream 1 live, stream 2 off
    dp_wr(AVBUF, 0x124, 0x0);                          // release the reset
    return true;
}

// Unbind Linux's display driver from the controller and bind it again: the
// driver starts afresh, as at boot, and sets the controller up for the
// console itself (M4-I3). The console comes back in about 2 s.
#define DISPLAY_DEV "fd4a0000.display"
#define DISPLAY_DRV "/sys/bus/platform/drivers/zynqmp-display/"

static bool write_sys(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    bool ok = f && fputs(text, f) >= 0;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) fprintf(stderr, "pf8: %s: %s\n", path, strerror(errno));
    return ok;
}

static bool rebind_driver(void)
{
    if (!write_sys(DISPLAY_DRV "unbind", DISPLAY_DEV)) return false;
    usleep(500000);
    return write_sys(DISPLAY_DRV "bind", DISPLAY_DEV);
}

// Are the controller's settings still the ones pf8b_live left? Linux's
// driver changes them if it re-enables the display while it is live (the
// screen blanking and unblanking, R8-I3): it takes the video clock back
// (AV_BUF_AUD_VID_CLK_SOURCE) and changes the streams.
bool pf8b_still_ours(void)
{
    return pf8b_is_live() && (dp_rd(AVBUF, 0x70) & 0xF) == 0xC && dp_rd(AVBUF, 0x224) == 1;
}

bool pf8b_restore(void)
{
    // If the driver has re-enabled the display while it was live, putting
    // the saved registers back is not enough: the console stays dark (M4-I3,
    // docs/video-hardware.md). The driver's own idea of the screen is then
    // wrong, so the driver is started afresh instead.
    if (!pf8b_is_live() && access(SAVE_FILE, F_OK) != 0) {
        fputs("pf8: already showing the console\n", stderr);
        return true;
    }
    if (!pf8b_still_ours() || access(DRIVER_FILE, F_OK) == 0) {
        fputs("pf8: the display driver has changed the controller's settings since `live`: "
              "restarting the driver\n", stderr);
        unlink(SAVE_FILE);
        unlink(DRIVER_FILE);
        return rebind_driver();
    }
    FILE *f = fopen(SAVE_FILE, "r");
    if (!f) {
        fprintf(stderr, "pf8: nothing saved in %s: restarting the display driver\n", SAVE_FILE);
        return rebind_driver();
    }
    uint32_t saved[N_DP_REGS];
    bool have[N_DP_REGS] = {false};
    char name[64];
    unsigned v;
    while (fscanf(f, "%63s %x", name, &v) == 2)
        for (size_t i = 0; i < N_DP_REGS; i++)
            if (!strcmp(name, dp_regs[i].name)) saved[i] = v, have[i] = true;
    fclose(f);
    for (size_t i = 0; i < N_DP_REGS; i++)
        if (!have[i]) {
            fprintf(stderr, "pf8: %s has no %s\n", SAVE_FILE, dp_regs[i].name);
            return false;
        }
    dp_wr(AVBUF, 0x124, 0x2);
    size_t srst = 0;
    for (size_t i = 0; i < N_DP_REGS; i++) {
        if (dp_regs[i].block == AVBUF && dp_regs[i].off == 0x124) {
            srst = i;
            continue;
        }
        dp_wr(dp_regs[i].block, dp_regs[i].off, saved[i]);
    }
    dp_wr(AVBUF, 0x124, saved[srst]);
    unlink(SAVE_FILE);
    return true;
}
