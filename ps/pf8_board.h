// What the ARM side's programs share (milestone 4): the board design's
// registers, reached through Linux's UIO driver, and switching the
// DisplayPort controller between Linux's console and the board design's
// live video (R8). docs/video-hardware.md explains them.
#ifndef PF8_BOARD_H
#define PF8_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Register byte offsets (hw/board/rtl/pf8_board_regs.sv).
enum {
    PF8B_ID = 0x00,            // 0x50463842, "PF8B"
    PF8B_CYCLES = 0x04,        // 100 MHz cycles
    PF8B_CONTROL = 0x08,       // bit 0 video on; bit 1 hold the GPU in reset
    PF8B_STATUS = 0x0C,        // bit 0 pixel clock locked; bit 1 GPU idle; bit 2 read-back word waiting
    PF8B_VIDEO_FRAMES = 0x10,  // pictures scanout has finished
    PF8B_GPU_FLIPS = 0x14,     // frames the GPU has finished
    PF8B_GPU_SHOWN = 0x18,     // the GPU_FLIPS number of the frame on screen
    PF8B_GPU_ERRORS = 0x1C,    // malformed commands skipped
    PF8B_GPU_FREE = 0x20,      // room in the command FIFO, words
    PF8B_GPU_CMD = 0x24,       // write: one command word
    PF8B_GPU_DROPPED = 0x28,   // words written while the FIFO was full
    PF8B_GPU_RB = 0x2C,        // read: one read-back word (0 if none)
};
#define PF8B_ID_VALUE 0x50463842u
#define PF8B_CONTROL_VIDEO_ON 1u
#define PF8B_CONTROL_GPU_RESET 2u
#define PF8B_STATUS_LOCKED 1u
#define PF8B_STATUS_IDLE 2u
#define PF8B_STATUS_RB 4u

// The board design's registers, mapped. Exits with a message if the design
// is not loaded (no UIO device named "pf8") or is not ours.
volatile uint32_t *pf8b_open(void);

static inline uint32_t pf8b_rd(volatile uint32_t *r, unsigned off) { return r[off / 4]; }
static inline void pf8b_wr(volatile uint32_t *r, unsigned off, uint32_t v) { r[off / 4] = v; }

// Hold the GPU in reset for a moment and let it go: an empty FIFO, no
// frames, a black screen, the counters at 0. CONTROL's other bits are kept.
void pf8b_gpu_reset(volatile uint32_t *r);

// Send words, never more at a time than GPU_FREE says there is room for.
// Read-back words arriving meanwhile are dropped (read them with
// pf8b_rd(r, PF8B_GPU_RB) if they matter).
void pf8b_send(volatile uint32_t *r, const uint32_t *w, size_t n);

// The DisplayPort controller (R8 section 8). pf8b_live saves the
// controller's settings to a file the first time, then switches its video
// input to the board design's live video. pf8b_restore puts back what was
// saved and deletes the file. Both return false (with a message) on
// failure. pf8b_is_live: whether the controller takes live video now.
// If Linux's driver has re-enabled the screen while it was live, putting
// the saved settings back is not enough (M4-I3): pf8b_restore then restarts
// the driver instead (unbind and bind), which brings the console back in
// about 2 s.
bool pf8b_live(void);
bool pf8b_restore(void);
bool pf8b_is_live(void);
// Whether the controller still has exactly the settings pf8b_live made (the
// display driver changes them if it re-enables the screen meanwhile), and
// whether pf8b_live has saved Linux's settings and not been restored since.
bool pf8b_still_ours(void);
bool pf8b_went_live(void);
// Print the controller's registers that pf8b_live changes.
void pf8b_show_dp(void);

// Seconds since some fixed time, from the monotonic clock.
double pf8b_now(void);

#endif
