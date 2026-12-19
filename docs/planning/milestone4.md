# Milestone 4: video on the board

Status: outline only, not designed yet. It will be designed at the check-in
after M3. Everything below is *from Claude, tentative* unless marked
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

*From user:* get video from the PL onto HDMI: the scanout block sends
pixels into the PS DisplayPort controller's live input, first as a test
pattern, then as GPU frames.

Done when: a GPU-drawn game frame, produced from a recorded command trace,
shows on HDMI and is checked through the KVM.

![A PS trace player drives the GPU in the PL over AXI; scanout sends live video to the DisplayPort controller and on to HDMI](img/m4-video-board.svg)

## 2. Decisions this milestone starts from

- *From user:* Vivado 2026.x with its free yearly licence; generated
  bitstreams and overlays are not committed
  ([R4](../research/r4-kv260-workflow.md)).
- *From user:* video goes straight from the PL into the DisplayPort live
  input. Try R5's Option B first, and work hard on the direct options
  before considering the memory route
  ([R5](../research/r5-dp-live-video.md)).
- *From architecture draft:* 1280×720 at 60 Hz, each pixel scaled 5×, centred
  with black borders.

## 3. Phases (outline)

1. **Needs the owner:** install Vivado and its licence on linux-dev.
2. Smallest board design from a Tcl script: one register reachable from
   Linux through UIO.
3. Scanout block in SystemVerilog with a test pattern, checked in
   simulation, then on the board through the live input (Option B).
4. GPU on the board, driven by a PS program replaying a command trace.
5. Record clock speeds and FPGA use.

## 4. What we know so far

- *From research:* the board's Linux can load our designs at run time with
  `xmutil`, and UIO is ready
  ([R4 section 5](../research/r4-kv260-workflow.md#5-loading-on-the-kv260)).
- *From research:* the live-input register addresses and values are
  confirmed on our board; whether the Linux driver leaves them alone is not
  ([R5 section 4](../research/r5-dp-live-video.md#4-the-controllers-live-input)).
- *From research:* a hung board is recovered with the smart plug
  ([R4 section 7](../research/r4-kv260-workflow.md#7-recovering-from-mistakes)).

## 5. Investigations carried in

- [R4-I1](../research/r4-kv260-workflow.md#r4-i1-install-vivado),
  [R4-I2](../research/r4-kv260-workflow.md#r4-i2-minimal-tcl-build),
  [R4-I3](../research/r4-kv260-workflow.md#r4-i3-confirm-pl-addresses).
- [R5-I1 to R5-I4](../research/r5-dp-live-video.md#7-not-yet-answered):
  live-input signals and trying Options B, then A and C.
- [R2-I1, R2-I2](../research/r2-calyx-filament.md#9-not-yet-answered) and
  [R3-I2](../research/r3-riscv-core.md#8-not-yet-answered): clock speeds and
  FPGA size.

## 6. Open questions

None yet; raised at the check-in after M3.
