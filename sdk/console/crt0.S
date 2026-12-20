# Start-up code for programs on the pico-f8 console (docs/console-hardware.md).
# The loader has already cleared program RAM, so .bss is zero; nothing to copy.
  .section .text.start
  .globl _start
_start:
  la sp, _stack_top
  la t0, pf8_trap         # exceptions go to pf8_trap below
  csrw mtvec, t0
  li t0, (1 << 13)        # mstatus.FS = Initial: float instructions trap until this is set
  csrs mstatus, t0
  call main
  li t0, 0x10000028       # main returned: write its result to EXIT
  sw a0, 0(t0)
1: j 1b

# An exception (illegal instruction, misaligned jump, ...): end the program
# with EXIT = 0xE000_0000 + mcause, so a test bench sees what happened rather
# than the program silently starting again. CV32E40P keeps only bits 31:8 of
# mtvec, so the handler must start on a 256-byte boundary.
  .p2align 8
pf8_trap:
  csrr t0, mcause
  li t1, 0xE0000000
  or t0, t0, t1
  li t1, 0x10000028
  sw t0, 0(t1)
1: j 1b
