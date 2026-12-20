// The SDK's runtime on the pico-f8 console: the port functions on the
// console's registers (sdk/src/pf8_port.h), and main, which runs the game
// one frame per frame tick (docs/console-hardware.md).
//
// The desktop runtime (desktop/runtime.c) is the same idea on a PC: there
// the "GPU" is the C reference model and the frame tick is a 60 Hz timer.
#include <stdint.h>

#include "pf8_console.h"
#include "pf8_port.h"

void pf8_port_gpu_write(uint32_t word) { PF8_GPU_CMD = word; }   // waits while the FIFO is full

uint32_t pf8_port_gpu_read(void) { return PF8_GPU_READ; }        // waits for the word

// Six buttons a player, as on the desktop: player 0 in BUTTONS bits 7:0,
// player 1 in bits 15:8.
int pf8_port_buttons(int player)
{
    if (player < 0 || player > 1) return 0;
    return (int)(PF8_BUTTONS >> (8 * player)) & 0x3F;
}

void pf8_port_print(const char *s)
{
    while (*s) PF8_DEBUG_CHAR = (uint8_t)*s++;
    PF8_DEBUG_CHAR = '\n';
}

int main(void)
{
    pf8__startup(PF8_SEED);
    for (;;) {
        (void)PF8_FRAME_WAIT;   // wait for the frame tick; BUTTONS now holds this frame's buttons
        pf8__frame();           // input, pf8_update, pf8_draw, FLIP
    }
}
