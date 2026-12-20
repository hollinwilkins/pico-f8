// console_gpu_read: VRAM_WRITE then VRAM_READ through the registers. The CPU
// reads each word as soon as it sends the command, so GPU_READ makes it wait
// for the GPU. The program compares the bytes itself; the bench also checks
// each read-back word against the reference model.
#include "gpu.h"

static uint8_t sent[4096], got[4096];

static void vram_write(uint32_t addr, const uint8_t *src, int n)
{
    // At most 253 data words per command (the count field is 8 bits).
    while (n > 0) {
        int len = n < 253 * 4 ? n : 253 * 4, words = (len + 3) / 4;
        gpu_send(PF8G_CMD_HEADER(PF8G_OP_VRAM_WRITE, 2 + words, 0));
        gpu_send(addr);
        gpu_send((uint32_t)len);
        for (int w = 0; w < words; w++) {
            uint32_t v = 0;
            for (int b = 0; b < 4 && 4 * w + b < len; b++) v |= (uint32_t)src[4 * w + b] << (8 * b);
            gpu_send(v);
        }
        addr += len;
        src += len;
        n -= len;
    }
}

static void vram_read(uint8_t *dst, uint32_t addr, int n)
{
    gpu_send(PF8G_CMD_HEADER(PF8G_OP_VRAM_READ, 2, 0));
    gpu_send(addr);
    gpu_send((uint32_t)n);
    for (int i = 0; i < n; i += 4) {
        uint32_t w = PF8_GPU_READ;
        for (int b = 0; b < 4 && i + b < n; b++) dst[i + b] = (uint8_t)(w >> (8 * b));
    }
}

int main(void)
{
    CHECK_EQ("read-back empty at start", PF8_GPU_STATUS >> 2 & 1, 1);
    uint32_t rng = 99;
    for (int i = 0; i < 4096; i++) {
        rng = rng * 1664525u + 1013904223u;
        sent[i] = (uint8_t)(rng >> 24);
    }
    vram_write(0xA000, sent, 4096);
    vram_read(got, 0xA000, 4096);   // the longest one read
    int diff = 0;
    for (int i = 0; i < 4096; i++) diff += got[i] != sent[i];
    CHECK_EQ("bytes that differ", diff, 0);

    // Short reads at odd addresses: 1, 3 and 5 bytes.
    for (int n = 1; n <= 5; n += 2) {
        vram_read(got, 0xA000 + 7 * (uint32_t)n, n);
        for (int i = 0; i < n; i++) CHECK_EQ("short read", got[i], sent[7 * n + i]);
    }
    CHECK_EQ("read-back empty at end", PF8_GPU_STATUS >> 2 & 1, 1);
    return failures;
}
