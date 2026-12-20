// console_gpu_flood: 2 000 small rectangles (8 000 command words) sent as
// fast as the CPU can, in four frames. The GPU draws far slower than the CPU sends, so its command FIFO
// fills and GPU_CMD makes the CPU wait; the bench checks that every word
// arrived, in order, against the reference model (each frame and the end
// state). Here the program checks it did see the FIFO full.
#include "gpu.h"

int main(void)
{
    uint32_t seen_full = 0, rng = 12345;
    for (int i = 0; i < 2000; i++) {
        rng = rng * 1664525u + 1013904223u;
        int x = (int)(rng >> 8 & 127), y = (int)(rng >> 16 & 127), size = 1 + (int)(rng >> 24 & 15);
        gpu_rectfill(x, y, x + size, y + size, (int)(rng & 15));
        if (PF8_GPU_STATUS & 2) seen_full++;
        if (i % 500 == 499) gpu_flip();
    }
    put_str("FIFO full after ");
    put_hex(seen_full);
    put_str(" of 2000 rectangles (hex)\n");
    CHECK_EQ("FIFO seen full", seen_full > 200, 1);
    CHECK_EQ("flips", PF8_GPU_FLIPS <= 4, 1);
    return failures;
}
