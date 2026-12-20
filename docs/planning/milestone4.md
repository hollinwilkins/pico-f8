# Milestone 4: video on the board

Status: done (2026-12-20). Designed and agreed at the check-in
(2026-12-19), then built in four phases. The guide is
[video-hardware.md](../video-hardware.md).
Research [R8](../research/r8-video-on-the-board.md) came first; this
design follows from it. Everything below is *from Claude, tentative*
unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases](#3-phases)
  - [3.1 P1: scanout in simulation](#31-p1-scanout-in-simulation)
  - [3.2 P2: the board design](#32-p2-the-board-design)
  - [3.3 P3: game frames on HDMI](#33-p3-game-frames-on-hdmi)
  - [3.4 P4: the whole game at 60 fps](#34-p4-the-whole-game-at-60-fps)
- [4. Design](#4-design)
  - [4.1 What the board design is made of](#41-what-the-board-design-is-made-of)
  - [4.2 Clocks and resets](#42-clocks-and-resets)
  - [4.3 Scanout](#43-scanout)
  - [4.4 The display buffer between two clocks](#44-the-display-buffer-between-two-clocks)
  - [4.5 Registers](#45-registers)
  - [4.6 The PS programs](#46-the-ps-programs)
  - [4.7 Checking frames through the KVM](#47-checking-frames-through-the-kvm)
  - [4.8 Testing in simulation](#48-testing-in-simulation)
  - [4.9 Files and build](#49-files-and-build)
- [5. Investigations](#5-investigations)
- [6. Open questions](#6-open-questions)

## 1. Goal

*From user:* get video from the PL onto HDMI: the scanout block sends
pixels into the PS DisplayPort controller's live input, first as a test
pattern, then as GPU frames.

R8 already sent a test pattern this way
([R8, 8](../research/r8-video-on-the-board.md#8-switching-to-live-video-r5-i2)),
so M4 goes straight to GPU frames.

Done when:

1. *From user:* a GPU-drawn game frame, produced from a recorded command
   trace, shows on HDMI and is checked through the KVM. Here "checked"
   means every one of its 128×128 pixels matches the C reference model's
   frame ([4.7](#47-checking-frames-through-the-kvm)).
2. The scanout block is tested in simulation first: its video timing, and
   whole frames compared with the reference model
   ([4.8](#48-testing-in-simulation)).
3. The whole game trace (948 frames) plays on the board at 60 fps with no
   late frames.
4. The video hardware is explained in a new guide,
   `docs/video-hardware.md`, written like
   [`console-hardware.md`](../console-hardware.md).

![A PS trace player drives the GPU in the PL over AXI; scanout sends live video to the DisplayPort controller and on to HDMI](img/m4-video-board.svg)

## 2. Decisions this milestone starts from

- *From user:* Vivado 2026.x; generated bitstreams and overlays are not
  committed ([R4](../research/r4-kv260-workflow.md)).
- *From user:* video goes straight from the PL into the DisplayPort live
  input; R5's Option B first ([R5](../research/r5-dp-live-video.md)).
- *From architecture draft:* 1280×720 at 60 Hz, each pixel scaled 5×,
  centred with black borders.
- *From user:* the GPU is only a GPU. Scanout, the board's registers and
  the trace player are separate parts around it.
- *From user*, at the check-in after R8:
  - M4-Q1: two display buffers, swapped at vertical blank, so frames never
    tear ([4.4](#44-the-display-buffer-between-two-clocks)).
  - M4-Q2: the 720p kernel argument stays on the board permanently, and is
    recorded in the board's setup notes.
  - M4-Q3: the PS programs are in C, cross-compiled on `linux-dev` and
    linked statically ([4.6](#46-the-ps-programs)).
- *From research* ([R8](../research/r8-video-on-the-board.md)):
  - Option B works: Linux trains the link at 720p (kernel argument
    `video=DP-1:1280x720@60`), then ten register writes switch the
    controller to the PL's video.
  - The PL makes the 74.25 MHz pixel clock with an MMCM from the 100 MHz
    PL clock, and all the timing; the controller goes by data-enable.
  - The driver sets the clock and timing source back whenever it
    re-enables the display, so something must watch and switch again.
  - The PS's port to the PL is 128 bits wide on this board; a SmartConnect
    converts it to our 32-bit registers.
  - Vivado's estimate of the PL clock (96.97 MHz) differs from the
    board's real 100 MHz, so the build times it at 10 ns itself.
- *Measured in M2 and M3:* the GPU alone meets 100 MHz with 2.9 ns to
  spare; the game's busiest frame keeps it busy for 10.9% of a 60 fps
  frame ([milestone 3, P5](milestone3.md#35-p5-the-whole-game)).

## 3. Phases

In order. Each phase ends with its tests passing, a section of the guide
written, and a check-in.

| Phase | Status | Where |
|---|---|---|
| P1 scanout in simulation | Done: 15 video tests pass; 17 bugs put in by hand all caught; the swap now waits for a copy (found by a test) | `hw/video/`, `hw/gpu/rtl/pf8_gpu_single.sv` |
| P2 the board design | Done: the board bench passes; timing met at 10 ns; the first hand-written commands on HDMI | `hw/board/`, `ps/` |
| P3 game frames on HDMI | Done: frames 1, 2, 60, 120, 500 and 948 pass the KVM check, which proved weaker than planned ([4.7](#47-checking-frames-through-the-kvm)) | `ps/`, `scripts/` |
| P4 the whole game at 60 fps | Done: 948 frames at 60.00 fps, 0 late; M4-I3 answered with a fix; M4-I2 partly (one unexplained freeze in 3 ½ hours); M4-I1 needs a person at the board | `ps/`, `scripts/`, `docs/` |

### 3.1 P1: scanout in simulation

- `pf8_scanout.sv`: 720p timing, the 5× picture, palette and colours
  ([4.3](#43-scanout)).
- The display buffer with a second port on the pixel clock, two banks,
  and the swap at vertical blank
  ([4.4](#44-the-display-buffer-between-two-clocks)).
- A Verilator bench with two clocks that runs the GPU and scanout
  together, captures the video and checks it
  ([4.8](#48-testing-in-simulation)).
- Guide: video timing, scanout, crossing between clocks.

Done. *Measured:* all 15 video tests pass in about 80 seconds, with the
42 earlier tests unchanged. The display buffer moved out of `pf8_gpu`
into `pf8_gpu_single` (M2's buffer, for the GPU bench and the console) and
`pf8_dispbuf` (the video path). In free-running tests about 50 `FLIP`s
finished while the picture was being read, and every picture was still
one whole frame. A test that aimed each `FLIP` at the moment of the swap
found that skipping a swap during a copy could keep finished frames off
the screen for ever; the swap now waits for the copy instead
([guide, 6.3](../video-hardware.md#63-the-swap)). 17 bugs put in by hand
are all caught ([guide, 7.4](../video-hardware.md#74-breaking-it-on-purpose)).

### 3.2 P2: the board design

- `hw/board/`: a Tcl build like R8's with the GPU, scanout, the MMCM and
  the board's registers ([4.1](#41-what-the-board-design-is-made-of),
  [4.5](#45-registers)); the overlay; a build script that prints timing
  and size.
- `ps/`: the first C program for the board, `pf8-video`, which replaces
  R8's `pf8-live`: switch to live video, watch, and switch back
  ([4.6](#46-the-ps-programs)). Cross-compiled on `linux-dev`.
- On the board: load the design, send a few hand-written commands (clear
  to a colour, draw a rectangle) with `pf8-video`, and see them on HDMI.
- Guide: the board design, the registers, the PS programs, and the
  board's setup notes (the 720p kernel argument, M4-Q2).

Done. *Measured:* the board bench (`board_core`: registers, a full FIFO,
the GPU held in reset, read-back, and 121 game frames through the video
output) passes, and catches 7 of 8 bugs put in by hand; the eighth changes
nothing ([guide, 8.4](../video-hardware.md#84-testing-it-in-simulation)).
The Vivado build takes about 3 minutes and meets timing at 10 ns with
2.36 ns to spare; the whole design is 4 296 LUTs and 20 block RAMs
([guide, 8.5](../video-hardware.md#85-size-and-timing)). On the board the
design loads, the pixel clock locks, `VIDEO_FRAMES` counts 59.97–59.99 a
second, and `pf8-video bars` and a hand-written clear and rectangle showed
on HDMI where they should. The top module's core is a module of its own,
`pf8_board_core`, so that all of it but the PS and the MMCM is simulated.

### 3.3 P3: game frames on HDMI

- `pf8-play`, the trace player: sends a recorded trace to the GPU, one
  frame per video frame, and can stop and hold any frame
  ([4.6](#46-the-ps-programs)).
- `scripts/kvm-frame.py`: turns a KVM snapshot back into a 128×128 frame
  and compares it with the reference model's
  ([4.7](#47-checking-frames-through-the-kvm)).
- Check six game frames (1, 2, 60, 120, 500 and the last). This meets the
  milestone's first "done when".
- Guide: checking frames through the KVM.

Done. *Measured:* all six frames pass. But the check cannot be "every pixel
matches", as planned: the KVM keeps colour only at half resolution and
softens it, so a lone pixel of one of the colours that share their
brightness with another (2 and 8, 9 and 11, 12 and 14) cannot be named. A
nearest-colour check failed about 60 such pixels on every right frame.
The check now compares brightness at every pixel and colour where the KVM
can see it ([4.7](#47-checking-frames-through-the-kvm),
[guide, 10](../video-hardware.md#10-checking-frames-on-hdmi)); it still
fails the frame before or after, swapped channels and the console. Every
pixel's exact colour remains checked in simulation.

### 3.4 P4: the whole game at 60 fps

- Play all 948 frames at 60 fps; `pf8-play` counts late frames, which must
  be zero.
- Record the board design's timing and size, next to M2's and M3's.
- The investigations R8 left open: replugging the monitor, hours of
  running, and getting the console back after a driver re-enable
  ([5](#5-investigations)).
- Guide: finished; the overview and the README updated.

Done. *Measured:* all 948 frames in 15.79 s, 60.00 game frames a second,
0 late frames, 0 words dropped, the GPU taking 1.46 ms of each frame on
average and 2.28 ms at most. Two soaks of the whole game, over and over, totalled 689 plays in about
3 ½ hours, every play at 60 fps with no late frames and every last frame
passing on HDMI; but the first ended with the board frozen (M4-I2, below).
M4-I3 is answered with a fix in
`pf8-video restore`; M4-I1 is not done ([5](#5-investigations)).

## 4. Design

### 4.1 What the board design is made of

![The board design: the PS reaches the board registers through a 128-bit port and a SmartConnect; the registers feed the GPU's command FIFO; the GPU fills the display buffer on the 100 MHz clock, and scanout reads it on the 74.25 MHz clock from the MMCM and sends live video to the DisplayPort controller](img/m4-board-blocks.svg)

- **The PS block and SmartConnect**, as in R8: `M_AXI_HPM0_FPD` at
  128 bits, converted to 32-bit AXI4-Lite, our window at `0xA000_0000`.
- **`pf8_board_regs`**: the registers the PS uses
  ([4.5](#45-registers)). It turns writes to `GPU_CMD` into pushes into the
  GPU's command FIFO.
- **`pf8_gpu`**, M2's GPU, unchanged inside, on the 100 MHz clock. Its
  display buffer moves out of it into a two-clock module of its own
  ([4.4](#44-the-display-buffer-between-two-clocks)), so the GPU gets
  ports for it instead.
- **`pf8_scanout`** on the 74.25 MHz pixel clock ([4.3](#43-scanout)).
- **The MMCM** that makes the pixel clock, as in R8.

The CPU from M3 is not in this design; it joins in M5. Until then the PS
plays the CPU's part by sending the GPU's commands.

### 4.2 Clocks and resets

| Clock | Made by | Runs | Timed at |
|---|---|---|---|
| `pl_clk0`, 100 MHz | the PS, as the boot firmware set it | the registers, the GPU, the display buffer's write side | 10 ns, set in the build script ([R8, 4.2](../research/r8-video-on-the-board.md#42-vivados-idea-of-the-pl-clock)) |
| pixel clock, 74.25 MHz | the MMCM, from `pl_clk0` | scanout, the display buffer's read side | derived by Vivado from the 10 ns |

- Everything crossing between the two clocks goes through one of three
  safe crossings: the two-clock display buffer, a two-flip-flop
  synchroniser for single bits that change rarely, or a toggle for events
  (R8's frame counter used one).
- The 100 MHz side resets from the PS's `pl_resetn0`; the GPU can also be
  held in reset by a register bit, so the player can start from a known
  state without reloading the design.
- The pixel side stays in reset until the MMCM reports `locked`.

### 4.3 Scanout

![Scanout: the picture is 640×640 at x 320 to 959, y 40 to 679; counters step a GPU pixel every 5 video pixels and lines; each pixel is read from the display buffer, mapped through the display palette and the 16 colours, and sent with the syncs delayed to match](img/m4-scanout.svg)

**Timing.** The same counters as R8's `r8_video`: x runs 0–1649 and y
0–749, with standard 720p syncs and data-enable
([R8, 6.3](../research/r8-video-on-the-board.md#63-timing-and-the-pixel-clock)).

**Where the picture goes.** 128 × 5 = 640, so the picture is 640×640,
centred: x from 320 to 959, y from 40 to 679. Everything else is black.

**Scaling without dividing.** Which GPU pixel a video pixel shows is
x − 320 divided by 5. Dividing is costly in hardware, so scanout keeps two
small counters instead: one counts 0–4 along the line and steps the GPU
column each time it wraps, and the same down the frame for rows. Each GPU
pixel is then shown for 5 pixels on each of 5 lines.

**Reading a pixel.** The display buffer holds the screen as PICO-8 does:
two pixels a byte, left pixel in the low four bits, 64 bytes a row. So the
byte address is row × 64 + column ÷ 2 (a shift), and column bit 0 picks
the half. One read every 10 video pixels is enough, but reading every
clock is simpler and costs nothing.

**Colours.** The 4-bit index goes through the frame's display palette
(`disp_pal`, 16 entries of 4 bits, as the GPU's `FLIP` leaves it), then
through a fixed table of PICO-8's 16 colours to 24-bit RGB, packed as
R[35:28], G[23:16], B[11:4].

**Lining up.** The RAM read takes a clock, and the two lookups take one
more each. Syncs and data-enable are delayed by the same number of clocks,
so every signal leaves together.

**Video off.** A register bit turns the picture off: syncs keep running,
pixels are black. The board design starts with it off.

### 4.4 The display buffer between two clocks

The display buffer is 8 KB in block RAM. The GPU writes it on the 100 MHz
clock when it runs `FLIP`; scanout reads it on the 74.25 MHz clock. Block
RAM has two ports, each with its own clock, so one RAM is the crossing:
the FPGA guarantees that a word written on one side can be read on the
other.

What it does not settle is **when**. `FLIP` takes 0.25 ms to copy a
frame; scanout spends 14 ms reading the picture, every 16.7 ms. If a
`FLIP` lands while the picture is being read, the top of the screen shows
the old frame and the bottom the new one, for one video frame: a
**tear**. There were two ways to handle it:

- **(A) One buffer, accept tears.** Simplest; 2 block RAMs, as today.
- **(B) Two buffers, swap at vertical blank.** The GPU always writes the
  back buffer; scanout reads the front one. When scanout reaches the end
  of the picture (line 680), if the GPU has finished a `FLIP` since the
  last swap, the two swap, and the new front buffer's palette is taken
  with it. If a copy is under way just then, the swap waits for it to end
  (0.25 ms, well inside the 2.4 ms of blank lines); found in P1, where
  skipping the swap instead could keep finished frames off the screen. 4 block RAMs instead of 2 (of
  144), and a small handshake between the clocks. The GPU is unchanged: it
  still writes "the display buffer".

*From user* (M4-Q1): (B). A game that scrolls would tear visibly with
(A), and (B) is cheap. The swap handshake is also where `disp_pal` crosses
the clocks safely: it is copied on the 100 MHz side at the swap and held
until the next one, so scanout never reads it while it changes.

### 4.5 Registers

Offsets from `0xA000_0000`. Reads of other addresses return `0xDEADBEEF`,
as in R8.

| Offset | Name | Access | Meaning |
|---|---|---|---|
| 0x00 | `ID` | read | `0x50463842`, "PF8B" |
| 0x04 | `CYCLES` | read | 100 MHz clock cycles, low 32 bits |
| 0x08 | `CONTROL` | read/write | bit 0 video on; bit 1 hold the GPU in reset |
| 0x0C | `STATUS` | read | bit 0 pixel clock locked; bit 1 GPU idle; bit 2 a read-back word is waiting |
| 0x10 | `VIDEO_FRAMES` | read | frames scanout has finished (counted at line 680) |
| 0x14 | `GPU_FLIPS` | read | frames the GPU has finished |
| 0x18 | `GPU_SHOWN` | read | the `GPU_FLIPS` number of the frame on screen |
| 0x1C | `GPU_ERRORS` | read | malformed commands the GPU skipped |
| 0x20 | `GPU_FREE` | read | room in the command FIFO, in words (0–512) |
| 0x24 | `GPU_CMD` | write | push one command word |
| 0x28 | `GPU_DROPPED` | read | words written to `GPU_CMD` while the FIFO was full, and lost |
| 0x2C | `GPU_RB` | read | take one `VRAM_READ` word (0 if none is waiting) |

**The PS never waits on the bus.** In M3 the CPU's store simply waits when
the FIFO is full. Here a waiting store would stall an ARM core inside the
bus, and if the GPU ever stopped, Linux would freeze and need a power
cycle ([R4, 7](../research/r4-kv260-workflow.md#7-recovering-from-mistakes)).
So the player reads `GPU_FREE` and writes at most that many words; a word
written to a full FIFO is dropped and counted, which a test can see.

### 4.6 The PS programs

Both are C programs in `ps/`, cross-compiled on `linux-dev` with Ubuntu's
`aarch64-linux-gnu-gcc` and linked statically, because `linux-dev`'s
Ubuntu 26.04 has a newer C library than the board's 24.04 (*measured:*
the board has no compiler). They reach our registers through UIO
(`/dev/uio*`, found by its name) and the DisplayPort controller through
`/dev/mem`, as root.

As built, these differ from the design below in four ways (*measured*
reasons in the guide, [9](../video-hardware.md#9-the-arm-side)):

- `restore` restarts the display driver (unbind and bind) when the driver
  has changed the controller since `live`, because putting the registers
  back then leaves the screen dark (M4-I3).
- Re-applying the switch when the driver takes the screen back happens in
  `pf8-video watch`, while it runs, not in the background.
- `pf8-play` waits for each frame to be on screen before sending the next,
  because a `FLIP` sent sooner overwrites a finished frame in the one back
  bank; a late frame is one that reaches the screen more than one video
  frame after the one before.
- `-n N` plays the first N frames and leaves the last on screen; `--hold
  S` waits S seconds at the end.

**`pf8-video`** does what R8's `pf8-live` did, in C, plus a watch:

- `pf8-video live`: save the controller's registers, then make the ten
  writes ([R8, 8.2](../research/r8-video-on-the-board.md#82-the-register-writes))
  and turn video on.
- `pf8-video restore`: put the saved values back.
- While live, it checks `CLK_SRC` and `OUTPUT` twice a second and writes
  the switch again if the driver has changed them
  ([R8, 9](../research/r8-video-on-the-board.md#9-when-the-driver-steps-back-in)).
- `pf8-video cmd <words...>`: push a few command words, for P2's first
  picture.

**`pf8-play <trace>`** plays a recorded trace:

1. Hold the GPU in reset and let it go, switch to live (the same code as
   `pf8-video`, shared as a small library).
2. For each frame: write its words as `GPU_FREE` allows, taking read-back
   words as they come; then wait until `GPU_FLIPS` counts it.
3. Wait for `VIDEO_FRAMES` to advance, so each game frame is shown for one
   video frame: 60 fps. If the GPU finished after the video frame it was
   meant for, count a **late frame**.
4. `--hold N` stops after frame N and keeps the picture on screen until
   stopped, for the KVM check. `--restore` switches back to the console at
   the end.

### 4.7 Checking frames through the KVM

`scripts/kvm.sh snap` gives a 1280×720 JPEG of the HDMI output.
`scripts/kvm-frame.py` turns it back into a frame:

1. Take the 640×640 picture at (320, 40).
2. For each of the 128×128 GPU pixels, average the middle 3×3 of its 5×5
   block, away from the edges JPEG blurs.
3. Pick the nearest of PICO-8's 16 colours, as the KVM shows them: squeezed
   into the 16–235 range
   ([R8, 8.3](../research/r8-video-on-the-board.md#83-what-showed-on-hdmi)).
4. Write a frame file, and compare it with the reference model's frame
   using `pf8frame compare`. Every pixel must match.

It also checks the borders are black, and fails if any colour is far from
every PICO-8 colour (a sign of a wrong format or a torn frame), rather than
rounding it to the nearest.

As built (*measured*, P3): steps 3 and 4 could not work as written.
"Every pixel must match" failed about 60 lone pixels on every right frame,
because the KVM's JPEG keeps colour at half resolution and its capture
softens it further, and several of PICO-8's colours differ only in colour,
not brightness. The script now works in the JPEG's own Y, Cb, Cr, with the
16 colours as the KVM shows them (measured from `pf8-video bars`), and
requires brightness within 20 at every pixel, colour within 30 where a
pixel's neighbours are the same colour and within 100 elsewhere. The
measurements behind those numbers, and what the check cannot see, are in
the [guide, 10](../video-hardware.md#10-checking-frames-on-hdmi).

### 4.8 Testing in simulation

`video_tb`, a Verilator bench, runs `pf8_gpu`, the display buffer and
`pf8_scanout` with both clocks. One step of the bench is a common unit
of time: the 100 MHz clock ticks every 297 units and the pixel clock
every 400, which is exactly 100 : 74.25. The bench feeds a trace to the
GPU and the reference model, as `gpu_tb` does, and captures every pixel
scanout sends.

Tests:

- **Timing:** 1650 clocks a line, 750 lines a frame, syncs and data-enable
  exactly where 720p puts them, 1280×720 pixels with data-enable high.
- **Frames:** for M2's test traces and the first game frames, every
  captured picture is black outside the 640×640 square, each 5×5 block is
  one colour, and the 128×128 frame read back from it matches the
  reference model's.
- **Palette:** a trace that changes the display palette between frames;
  each frame shows its own palette.
- **No tears:** a bench option makes the GPU `FLIP` at
  chosen lines; every captured picture must be one whole frame, and a new
  frame appears only after line 680.
- **Clock ratios:** the same tests with the pixel clock a little faster
  and slower, so nothing depends on the exact ratio.
- **Mutations:** as in M2 and M3, bugs put in by hand (an off-by-one in the
  timing, the wrong nibble, a missing delay) must each fail a test.

The pixel clock only ticks while the bench captures, so the GPU can run
to frame 120 at full simulation speed first.

### 4.9 Files and build

| Path | What |
|---|---|
| `hw/video/rtl/pf8_scanout.sv` | scanout |
| `hw/video/rtl/pf8_dispbuf.sv` | the two-clock display buffer (and swap) |
| `hw/video/tb/video_tb.cpp`, `video_check.h`, `hw/video/CMakeLists.txt` | the bench and its tests, in CMake like M2's and M3's |
| `hw/board/rtl/pf8_board.sv`, `pf8_board_core.sv`, `pf8_board_regs.sv` | the board's top module, everything below the PS, and the registers |
| `hw/board/tb/board_tb.cpp`, `hw/board/CMakeLists.txt` | the board bench and its test |
| `hw/board/fpga/build.tcl`, `pf8.dts`, `hw/board/build.sh` | the Vivado build, the overlay; `build.sh` also makes the `.bit.bin`, `.dtbo` and app folder, builds `ps/` and installs |
| `ps/` | `pf8-video`, `pf8-play` and their shared code; a CMake toolchain file for aarch64 |
| `scripts/kvm-frame.py`, `scripts/board-soak.sh` | the KVM frame check; the game played over and over |
| `docs/video-hardware.md` | the guide |

- `pf8_gpu.sv` changes only at its edge: the display buffer's write port
  becomes ports of the module, and the console (M3) gets the one-clock
  display buffer it had, so all M3 tests still pass unchanged.
- The overview's repository table gains `hw/video/`.
- The board build, like M3's FPGA build, is a script, not a CMake test,
  because it needs Vivado. The PS programs are a CMake project of their
  own (`ps/`), built by `hw/board/build.sh ps` with the cross compiler.

## 5. Investigations

| ID | Investigation | Why it matters | When | Answer |
|---|---|---|---|---|
| M4-I1 | Unplug and replug the KVM's HDMI while live ([R8-I1](../research/r8-video-on-the-board.md#12-not-yet-answered)) | A reconnected monitor should get the picture back | P4 | **Not done**: it needs someone to pull the cable; the KVM cannot. `pf8-video watch` during the replug will show whether the driver takes the screen back, and re-apply the switch if so |
| M4-I2 | Leave the game looping for hours ([R8-I2](../research/r8-video-on-the-board.md#12-not-yet-answered)) | R8 tested minutes | P4 | *Measured,* partly: two runs of `scripts/board-soak.sh`. The second, 1 h 51 min (365 plays), was clean throughout. The first froze the board after 1 h 39 min (324 clean plays): ping answered, ssh and the serial console did not, no picture; it needed a power cycle, and its kernel log was lost. Ubuntu's automatic updates were installing packages a minute before; the cause is not known. Carried to M5: record the serial console during long runs, and decide whether to turn off automatic updates on the board (they also changed the kernel from 6.8.0-1015 to 6.8.0-1036 during M4) ([guide, 11](../video-hardware.md#11-the-whole-game-at-60-fps)) |
| M4-I3 | Find what the driver's re-enable changes beyond the saved registers ([R8-I3](../research/r8-video-on-the-board.md#12-not-yet-answered)) | So `restore` always brings the console back | P4 | *Measured:* besides the video clock and streams, it clears the graphics layer's format and colour matrix, but putting those back too still leaves the screen dark: the driver's own state is wrong, and it no longer sends the console at all. Unbinding and binding the driver brings the console back in about 2 s without a reboot, and `live` works again after it. `restore` now does this when the driver has changed the controller ([guide, 9.2](../video-hardware.md#92-switching-the-screen-and-switching-it-back)) |
| M4-I4 | A static aarch64 program built on `linux-dev` runs on the board | The PS programs depend on it | Start of P2 | *Measured:* yes; `pf8-video` and `pf8-play` are static, built with Ubuntu's `aarch64-linux-gnu-gcc` 15.2 |

R4-I1 to R4-I3 and R5-I1 to R5-I4 were answered by
[R8](../research/r8-video-on-the-board.md#1-question-and-short-answer);
R2-I1, R2-I2 and R3-I2 by M2 and M3's FPGA builds.

## 6. Open questions

None. M4-Q1 to M4-Q3 were answered at the check-in
([2](#2-decisions-this-milestone-starts-from)).
