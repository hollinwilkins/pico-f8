// console_trap: an exception ends the program through crt0.S's handler with
// EXIT = 0xE000_0000 + mcause. Here the program jumps to an address outside
// program RAM: the bus answers each fetch there with 0, which is an
// illegal instruction (mcause 2), so the bench expects -x 0xE0000002. The
// core fetches ahead: it has asked for 3 words from that address before
// the first one reaches decode and traps, so the bench expects -b 3.
#include "check.h"

int main(void)
{
    put_str("jumping outside program RAM\n");
    void (*nowhere)(void) = (void (*)(void))0x30000000;
    nowhere();
    return 1;   // not reached
}
