# Milestone 3: the whole console in simulation

Status: outline only, not designed yet. It will be designed at the check-in
after M2. Everything below is *from Claude, tentative* unless marked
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

## 5. Investigations carried in

- [R3-I1](../research/r3-riscv-core.md#8-not-yet-answered): why divide and
  square root hang. Start of this milestone.
- [R3-I3](../research/r3-riscv-core.md#8-not-yet-answered): how much program
  RAM the game needs.
- New: how many frames per second the full-console simulation runs at, to
  decide how long a replay test can be.

## 6. Open questions

None yet; raised at the check-in after M2.
