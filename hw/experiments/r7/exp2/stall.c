// M3-I2: stores to a register that the bus holds off (data_gnt low), as a
// full GPU FIFO will. 1 000 words go out in a known order, mixed with RAM
// loads and stores; the bench checks each arrives once, in order, and the
// final RAM checksum shows nothing else was disturbed.
#include <stdint.h>
#define PUTW (*(volatile uint32_t *)0x10000000)
static uint32_t buf[1000];
int main(void)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 1000; i++) {
        uint32_t w = i * 2654435761u;
        buf[i] = w ^ sum;          // RAM store between register stores
        PUTW = w;
        sum += buf[i / 2];         // and a RAM load
    }
    PUTW = sum;
    return 0;
}
