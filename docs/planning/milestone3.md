# Milestone 3: the whole console in simulation

Status: outline only, not designed yet. The check-in after M2 is done
([section 2](#2-decisions-this-milestone-starts-from)); research
[R7](../research/r7-console-cpu.md) is done
([section 5](#5-investigations-carried-in)) and its question answered
([section 2](#2-decisions-this-milestone-starts-from)). The design is next. Everything below is *from Claude, tentative* unless marked
otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases (outline)](#3-phases-outline)
- [4. What we know so far](#4-what-we-know-so-far)
- [5. Investigations carried in](#5-investigations-carried-in)
- [6. Open questions](#6-open-questions)

## 1. Goal

*From user:* run the whole console in simulation: the RISC-V processor,
the SDK and the GPU, with the game loaded as a `.pf8` cart.

Done when: replaying M1's input log in the simulated console gives the same
frames as the desktop run.

![The test bench loads a .pf8 cart and an input log; CV32E40P runs the game and drives the GPU through MMIO registers; frames are compared with M1's](img/m3-console-sim.svg)

## 2. Decisions this milestone starts from

- *From user:* CV32E40P (RV32IMF) and pinned xPack GCC
  ([R3](../research/r3-riscv-core.md)).
- *From user:* the SDK has its own math functions; both builds use
  `-ffp-contract=off`.
- The `.pf8` format is drafted in the
  [architecture draft](../architecture.md#cart-format-pf8--proposed).
- *From user*, at the check-in after M2:
  - The sprite sheet, map and flags travel as sections of the `.pf8` cart;
    the SDK uploads them to the GPU at start-up.
  - When the GPU's command FIFO is full, the CPU's store waits in hardware
    until there is room; the SDK just writes.
  - Research doc R7 comes before the design
    ([section 5](#5-investigations-carried-in)).
  - Program RAM and the cart buffer are 128 KB each, in UltraRAM (16 of the
    chip's 64 blocks; no block RAM. This said 8 until R7 measured it: a
    block holds 4 096 words, so a 128 KB RAM of 32-bit words takes 8), if [M3-I6](#5-investigations-carried-in)
    confirms UltraRAM works; otherwise 64 KB each in block RAM. Raising
    the limits later is cheap, lowering them is not.
- *From user* (M3-Q5, after R7): the CPU's FPU is pipelined deeper so
  the whole console runs at 100 MHz on one clock. If that cannot be made
  to work, one 50 MHz clock for everything instead
  ([R7, section 12](../research/r7-console-cpu.md#12-open-questions)).

## 3. Phases (outline)

1. CPU subsystem in simulation: CV32E40P, program RAM, cart buffer, and
   memory-mapped registers (GPU FIFO, buttons, frame timer, debug print),
   as proposed in
   [R3 section 7](../research/r3-riscv-core.md#7-proposed-cpu-subsystem).
2. RISC-V side of the SDK: start-up code, linker script, the frame loop
   paced by the timer register, and the "send word" function writing the
   FIFO register.
3. `.pf8` writer tool and a test-bench loader standing in for the PS.
4. Connect the M2 GPU; replay the input log; compare frames.

## 4. What we know so far

- *From research:* CV32E40P runs C test programs in Verilator, and
  floating-point results match the desktop build bit for bit
  ([R3 section 4.3](../research/r3-riscv-core.md#43-simulation-result)).
- *From research:* floating-point divide and square root hang in Verilator;
  `-mno-fdiv` works around it
  ([R3 section 4.4](../research/r3-riscv-core.md#44-divide-and-square-root-hang-in-verilator)).
- *Measured* at the check-in (toward [R3-I3](../research/r3-riscv-core.md#8-not-yet-answered)):
  the game, SDK, font and assets compiled for RV32IMF (`-O2 -mno-fdiv`,
  newlib with no system calls) are 23 KB: about 10 KB of code including
  the software divide, 12 KB of sprite sheet, map and font, and 1 KB of
  data. Stack not yet measured.
- *From M2:* the GPU takes command words through a FIFO with a `full`
  flag and gives read-back words through a second FIFO
  ([gpu-hardware.md 4.4](../gpu-hardware.md#44-the-top-module)); a game
  frame keeps it busy for at most 13.6% of a 60 fps frame at 100 MHz.

## 5. Investigations carried in

*From user* (agreed at the check-in): one research doc, R7, before the design, as R6
came before M2's. It answers:

| ID | Investigation | Why it matters |
|---|---|---|
| M3-I1 | Why divide and square root hang in Verilator ([R3-I1](../research/r3-riscv-core.md#8-not-yet-answered)): a newer Verilator, `--timing`, the unit's own tests | Until fixed, games use software divide and square root (slower, 2 KB more code) |
| M3-I2 | CV32E40P's data port held waiting (`gnt` low) on a store to a full FIFO: does the core simply wait? | Confirms the owner's choice that a store to a full FIFO waits in hardware ([section 2](#2-decisions-this-milestone-starts-from)) |
| M3-I3 | Start-up code, linker script and C library for a bare-metal game (newlib nano or picolibc) | The RISC-V side of the SDK |
| M3-I4 | Simulation speed of CV32E40P plus the M2 GPU, in frames per second | How long a replay test can be on every build |
| M3-I5 | Program RAM the game needs, stack included ([R3-I3](../research/r3-riscv-core.md#8-not-yet-answered)) | Checks 128 KB is enough ([section 2](#2-decisions-this-milestone-starts-from)) |
| M3-I6 | Program RAM and cart buffer in UltraRAM: does Vivado build it, and does it answer in one cycle at 100 MHz? | Program RAM and the cart buffer go there ([section 2](#2-decisions-this-milestone-starts-from)) |
| M3-I7 | CV32E40P with its FPU on the FPGA: size and clock speed ([R3-I2](../research/r3-riscv-core.md#8-not-yet-answered)); added during R7 | Sets the CPU's clock |

*Measured*, all answered in [R7](../research/r7-console-cpu.md#1-question-and-short-answer):
the divide hang was a test-bench reset bug (hardware divide now matches the
PC); a held store simply waits; the game needs no C library, 19 KB of
program and 256 bytes of stack; its first 120 frames on the core send the
same GPU words as the desktop build; core plus GPU should simulate at about
1.7 frames a second (*estimated*); UltraRAM works through Vivado's XPM
macro; the core with its FPU reaches only about 68 MHz.

## 6. Open questions

None open.
