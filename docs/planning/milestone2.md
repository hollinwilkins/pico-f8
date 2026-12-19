# Milestone 2: the GPU subset in simulation

Status: outline only, not designed yet. It will be designed at the check-in
after M1, using what M1 measures. Everything below is *from Claude,
tentative* unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases (outline)](#3-phases-outline)
- [4. What we know so far](#4-what-we-know-so-far)
- [5. Investigations carried in](#5-investigations-carried-in)
- [6. Open questions](#6-open-questions)

## 1. Goal

*From user:* build the GPU subset the game needs in Calyx and run it in
simulation, matching the reference model pixel for pixel.

Done when: every frame of M1's recorded play-through, fed to the simulated
GPU as a command trace, matches the reference model's frame exactly.

![A Verilator test bench feeds M1's command trace into the GPU and compares its display buffer with M1's frames](img/m2-gpu-sim.svg)

## 2. Decisions this milestone starts from

- *From user:* GPU in Calyx via calyx-py; Filament only if measurements
  show a pipeline is needed
  ([R2](../research/r2-calyx-filament.md)).
- *From user:* the GPU is only a GPU: one command FIFO in, frames out.
- M1 fixes the command encodings and the reference model.

## 3. Phases (outline)

1. Command FIFO and 64 KB VRAM in SystemVerilog, with a test bench that
   reads M1 command traces.
2. Calyx decoder with `RESET`, `CLS`, `RECTFILL`, `RECT` and `FLIP` into the
   display buffer.
3. Draw state: camera, colour, palettes, transparency.
4. `SPR`, then `MAP`, then `GLYPH`.
5. `VRAM_WRITE` and `VRAM_READ` with a read-back register.
6. Whole-game traces: all frames match; record cycles per frame against the
   60 fps budget ([M1-I1](milestone1.md#m1-i1-work-per-frame)).

## 4. What we know so far

- *From research:* a Calyx loop with a fixed-timing body filled pixels at
  2.05 cycles each; with ordinary (dynamic) groups, 3.05
  ([R2 section 4.4](../research/r2-calyx-filament.md#44-measured-cost-of-control)).
- *From research:* the simulation flow (calyx-py → Calyx → Verilator) runs
  in seconds for small designs
  ([R2 section 8](../research/r2-calyx-filament.md#8-simulation-flow)).
- The game uses no floating point in the GPU, so the float units are not
  needed yet.

## 5. Investigations carried in

- [R2-I3](../research/r2-calyx-filament.md#9-not-yet-answered): build the
  FIFO-to-Calyx connection. First task of this milestone.
- [R2-I1](../research/r2-calyx-filament.md#9-not-yet-answered) and
  [R2-I2](../research/r2-calyx-filament.md#9-not-yet-answered): clock speed
  and FPGA size; answered at the first Vivado build (M4), or earlier if
  Vivado is installed sooner.

## 6. Open questions

None yet; raised at the check-in after M1.
