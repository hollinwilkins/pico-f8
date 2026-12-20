# Start-up code for R7's test programs: stack, FPU on, zero .bss, main, exit register.
  .section .text.start
  .globl _start
_start:
  la sp, _stack_top
  li t0, (1 << 13)        # mstatus.FS = Initial: FP instructions trap until this is set
  csrs mstatus, t0
  la t0, __bss_start      # zero .bss (on the board the PS loader will)
  la t1, __bss_end
2: bgeu t0, t1, 3f
  sw zero, 0(t0)
  addi t0, t0, 4
  j 2b
3: call main
  li t0, 0x10000004       # exit register
  sw a0, 0(t0)
1: j 1b
