// console_frame_fast and console_frame_timed: FRAME, FRAME_WAIT and BUTTONS.
// The seed says which mode the bench runs in: 0 for fast mode, otherwise the
// timed mode's period in cycles. The bench's input log (tests/buttons.log)
// holds button byte (37 * i + 5) & 0xFF for frame i.
#include "gpu.h"

int main(void)
{
    uint32_t period = PF8_SEED;
    uint32_t f0 = PF8_FRAME;
    if (period == 0) CHECK_EQ("no ticks before the first wait (fast mode)", f0, 0);
    uint32_t last = 0;
    for (uint32_t k = 1; k <= 8; k++) {
        if (period == 0 && k == 4) gpu_rectfill(0, 0, 127, 127, 9);   // keep the GPU busy a while
        uint32_t f = PF8_FRAME_WAIT;
        uint32_t now = PF8_CYCLES;
        CHECK_EQ("FRAME_WAIT returns the new frame", f, f0 + k);
        CHECK_EQ("FRAME agrees", PF8_FRAME, f);
        CHECK_EQ("BUTTONS for this frame", PF8_BUTTONS, (37 * (f - 1) + 5) & 0xFF);
        if (period == 0) {
            // Fast mode: the tick waits for the GPU to finish.
            CHECK_EQ("GPU idle at the tick", PF8_GPU_STATUS & 1, 1);
            if (k != 4) CHECK_EQ("fast tick is quick", now - last < 100 || k == 1, 1);
        } else if (k > 1) {
            CHECK_EQ("cycles between ticks", now - last, period);
        }
        last = now;
    }
    return failures;
}
