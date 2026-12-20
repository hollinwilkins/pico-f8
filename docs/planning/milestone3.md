# Milestone 3: the whole console in simulation

Status: outline only, not designed yet. Check-in after M2 in progress:
questions in [section 6](#6-open-questions), research proposed in
[section 5](#5-investigations-carried-in). Everything below is *from Claude, tentative* unless marked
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

*From Claude, proposed:* one research doc, R7, before the design, as R6
came before M2's. It answers:

| ID | Investigation | Why it matters |
|---|---|---|
| M3-I1 | Why divide and square root hang in Verilator ([R3-I1](../research/r3-riscv-core.md#8-not-yet-answered)): a newer Verilator, `--timing`, the unit's own tests | Until fixed, games use software divide and square root (slower, 2 KB more code) |
| M3-I2 | CV32E40P's data port held waiting (`gnt` low) on a store to a full FIFO: does the core simply wait? | Confirms the owner's choice that a store to a full FIFO waits in hardware ([section 2](#2-decisions-this-milestone-starts-from)) |
| M3-I3 | Start-up code, linker script and C library for a bare-metal game (newlib nano or picolibc) | The RISC-V side of the SDK |
| M3-I4 | Simulation speed of CV32E40P plus the M2 GPU, in frames per second | How long a replay test can be on every build |
| M3-I5 | Program RAM the game needs, stack included ([R3-I3](../research/r3-riscv-core.md#8-not-yet-answered)) | Sizes program RAM ([M3-Q1](#6-open-questions)) |
| M3-I6 | Program RAM and cart buffer in UltraRAM: does Vivado build it, and does it answer in one cycle at 100 MHz? | UltraRAM is otherwise unused ([M3-Q1](#6-open-questions)) |

## 6. Open questions

Raised at the check-in after M2 (*from Claude*). M3-Q1, M3-Q3 and M3-Q4
are answered ([section 2](#2-decisions-this-milestone-starts-from)); the
one left is renumbered M3-Q1.

**M3-Q1: how big may a cart and program RAM be?**

- *Program RAM* holds the game's code, data, stack and heap. The cart
  *buffer* holds the whole `.pf8` file, read-only, so the SDK can read
  asset sections at start-up and on `pf8_reload`.
- *Measured:* the game needs about 23 KB of each. A PICO-8 cart's data
  alone is about 17 KB, and compiled C is larger than PICO-8's
  token-limited Lua, so a bigger game could need several times this.
- *Cost:* only on-chip memory. The chip has 144 block RAM tiles (4.5 KB)
  and 64 UltraRAM blocks (36 KB). The GPU uses 18 block RAM tiles; video
  output and sound will want more block RAM later. Nothing uses UltraRAM.
  UltraRAM can't be filled by the bitstream, but program RAM and the cart
  buffer are filled by the PS anyway ([M3-I6](#5-investigations-carried-in)).
- *Limits:* raising a limit later is easy (one parameter and the linker
  script); lowering it breaks games that grew into it. PICO-8 keeps its
  limits small on purpose, to shape its games.

| Option | Program RAM, cart buffer | Uses |
|---|---|---|
| A (recommended) | 128 KB each, in UltraRAM | 8 of 64 UltraRAMs; no block RAM |
| B | 64 KB each, in UltraRAM: a deliberate, PICO-8-like limit | 4 UltraRAMs |
| C | 64 KB each, in block RAM | 32 tiles, 22% of block RAM |
