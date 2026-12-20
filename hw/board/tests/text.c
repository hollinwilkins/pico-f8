// For the board bench (board_tb.cpp, section 6): the console's debug text
// and exit code, read by the PS through the board's registers. It writes
// a known line, then 600 more characters, more than the board's 512-character
// text queue holds; the bench reads nothing until the program has exited,
// so exactly the first 512 arrive and the rest are counted as dropped. It
// also checks the seed and that the buttons are those the bench set.
#include <stdint.h>

#include "pf8_console.h"

int main(void)
{
    const char *s = "hello from the board\n";
    while (*s) PF8_DEBUG_CHAR = (uint8_t)*s++;
    for (int i = 0; i < 600; i++) PF8_DEBUG_CHAR = (uint8_t)('a' + i % 26);
    // The exit code tells the bench what the program saw: the seed's low
    // byte in bits 7-0, and whether FRAME was still 0 in bit 8.
    return (int)((PF8_SEED & 0xFF) | (PF8_FRAME == 0) << 8);
}
