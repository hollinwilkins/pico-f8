// The console's registers, as the RISC-V side of the SDK sees them
// (docs/planning/milestone3.md, section 4.3; docs/console-hardware.md).
// Registers are whole 32-bit words: use only 32-bit loads and stores.
#ifndef PF8_CONSOLE_H
#define PF8_CONSOLE_H

#include <stdint.h>

#define PF8_REG(off) (*(volatile uint32_t *)(0x10000000u + (off)))

#define PF8_GPU_CMD     PF8_REG(0x00)  // write: a command word; waits while the FIFO is full
#define PF8_GPU_READ    PF8_REG(0x04)  // read: a VRAM_READ word; waits until there is one
#define PF8_GPU_STATUS  PF8_REG(0x08)  // read: bit 0 idle, bit 1 FIFO full, bit 2 read-back empty
#define PF8_GPU_FLIPS   PF8_REG(0x0C)  // read: frames the GPU has finished
#define PF8_BUTTONS     PF8_REG(0x10)  // read: buttons at the last frame tick
#define PF8_FRAME       PF8_REG(0x14)  // read: frame ticks since reset
#define PF8_FRAME_WAIT  PF8_REG(0x18)  // read: waits for the next tick, returns FRAME
#define PF8_SEED        PF8_REG(0x1C)  // read: random seed, set by the loader
#define PF8_CYCLES      PF8_REG(0x20)  // read: clock cycles since reset
#define PF8_DEBUG_CHAR  PF8_REG(0x24)  // write: one character of debug text
#define PF8_EXIT        PF8_REG(0x28)  // write: end a test program with this code
#define PF8_BAD_ACCESS  PF8_REG(0x2C)  // read: bad accesses since reset

// Exit code crt0.S writes when the program takes an exception (an illegal
// instruction, a misaligned jump...): this plus the mcause value.
#define PF8_EXIT_TRAP 0xE0000000u

// The cart buffer: the whole .pf8 file, read-only.
#define PF8_CART_BASE 0x20000000u

#endif
