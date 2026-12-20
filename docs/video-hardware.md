# The pico-f8 video hardware: a guide for newcomers

Status: covers milestone 4's P1 (video timing, scanout, the two-clock
display buffer, and how they are tested in simulation). The board design,
the programs on the ARM side and checking frames on HDMI come with P2–P4.
The design and its reasons are in [milestone4.md](planning/milestone4.md);
the research behind it in [R8](research/r8-video-on-the-board.md). This
guide explains how it works.

Contents

- [1. How to read this guide](#1-how-to-read-this-guide)
- [2. Video from the outside](#2-video-from-the-outside)
- [3. What a video signal is](#3-what-a-video-signal-is)
  - [3.1 Pixels, lines and frames](#31-pixels-lines-and-frames)
  - [3.2 Blanking and syncs](#32-blanking-and-syncs)
  - [3.3 720p in numbers](#33-720p-in-numbers)
- [4. Scanout](#4-scanout)
  - [4.1 Where am I?](#41-where-am-i)
  - [4.2 Placing and scaling the picture](#42-placing-and-scaling-the-picture)
  - [4.3 From a byte to a colour](#43-from-a-byte-to-a-colour)
  - [4.4 Keeping everything in step](#44-keeping-everything-in-step)
- [5. Two clocks](#5-two-clocks)
  - [5.1 Why two](#51-why-two)
  - [5.2 What goes wrong between clocks](#52-what-goes-wrong-between-clocks)
  - [5.3 Three safe ways across](#53-three-safe-ways-across)
- [6. The display buffer](#6-the-display-buffer)
  - [6.1 Tearing](#61-tearing)
  - [6.2 Two banks](#62-two-banks)
  - [6.3 The swap](#63-the-swap)
  - [6.4 Taking the GPU out of its buffer](#64-taking-the-gpu-out-of-its-buffer)
- [7. Testing](#7-testing)
  - [7.1 A bench with two clocks](#71-a-bench-with-two-clocks)
  - [7.2 What it checks](#72-what-it-checks)
  - [7.3 The tests](#73-the-tests)
  - [7.4 Breaking it on purpose](#74-breaking-it-on-purpose)
- [Appendix A. Glossary](#appendix-a-glossary)
- [Appendix B. Files](#appendix-b-files)

## 1. How to read this guide

This guide follows on from the [GPU guide](gpu-hardware.md) and the
[console guide](console-hardware.md). The GPU guide's
[section 2](gpu-hardware.md#2-hardware-in-five-minutes) (wires, registers,
the clock, simulation) and
[section 4.1](gpu-hardware.md#41-reading-systemverilog) (reading
SystemVerilog) are assumed. Everything here is plain SystemVerilog, short
enough to read alongside: [`pf8_scanout.sv`](../hw/video/rtl/pf8_scanout.sv)
and [`pf8_dispbuf.sv`](../hw/video/rtl/pf8_dispbuf.sv).

## 2. Video from the outside

The GPU draws a frame into its screen in VRAM, and its `FLIP` command
copies the finished frame into the **display buffer**. Until now nothing
read that buffer. This milestone adds the part that does: **scanout**,
which reads the buffer again and again, 60 times a second, and turns it
into a video signal for the screen.

![The board design: the PS reaches the board registers through a 128-bit port and a SmartConnect; the registers feed the GPU's command FIFO; the GPU fills the display buffer on the 100 MHz clock, and scanout reads it on the 74.25 MHz clock and sends live video to the DisplayPort controller](planning/img/m4-board-blocks.svg)

On the KV260 the HDMI socket is not wired to the FPGA. It is fed by the
DisplayPort controller in the ARM side of the chip (the PS), which can take
its picture from the FPGA as **live video**: a pixel clock, sync signals
and one pixel per clock. [R8](research/r8-video-on-the-board.md) showed
that this works. So scanout's job is to produce exactly that signal.

## 3. What a video signal is

### 3.1 Pixels, lines and frames

A screen is drawn the way you read a page: left to right along a line,
then the next line down, top to bottom. A video signal sends the pixels in
that order, one per tick of the **pixel clock**, and starts again at the
top for the next **frame**.

### 3.2 Blanking and syncs

Between the end of one line and the start of the next, and between the
last line and the first, the signal sends no picture: this is
**blanking**. It dates from tube screens, whose beam needed time to fly
back, and survives because the time is now used for other things (HDMI
sends sound in it).

Three signals tell the receiver where it is:

- **hsync** (horizontal sync): a pulse in each line's blanking, "a new line
  is coming".
- **vsync** (vertical sync): a pulse lasting a few lines in each frame's
  blanking, "a new frame is coming".
- **data-enable**: high exactly while the pixel is part of the picture.

The gaps around each sync pulse have names: the **front porch** comes
before it, the **back porch** after it. R8 found that the DisplayPort
controller goes by data-enable alone
([R8, 8.4](research/r8-video-on-the-board.md#84-which-signals-the-controller-uses)),
but scanout sends all three as the standard says.

### 3.3 720p in numbers

![720p timing: a line is 1280 active pixels, 110 front porch, 40 sync, 220 back porch; a frame is 720 active lines and 30 blank](research/img/r8-720p-timing.svg)

- A line is 1650 pixel clocks: 1280 of picture, then 110 of front porch, 40
  of hsync and 220 of back porch.
- A frame is 750 lines: 720 of picture, then 5 of front porch, 5 of vsync
  and 20 of back porch.
- 1650 × 750 × 60 frames a second = 74 250 000 pixels a second, so the
  pixel clock is 74.25 MHz.

These numbers are a standard (CEA-861) that every screen knows, and they
are the same mode Linux sets up before we take over.

## 4. Scanout

![Scanout: the picture is 640×640 at x 320 to 959, y 40 to 679; counters step a GPU pixel every 5 video pixels and lines; each pixel is read from the display buffer, mapped through the display palette and the 16 colours, and sent with the syncs delayed to match](planning/img/m4-scanout.svg)

### 4.1 Where am I?

Scanout's heart is two counters on the pixel clock: `x` counts 0 to 1649
along a line, and `y` counts 0 to 749 down the frame, stepping each time
`x` wraps. Everything else is worked out from them:

```systemverilog
assign active = x < H_ACTIVE && y < V_ACTIVE;                  // data-enable
assign hs = x >= H_ACTIVE + H_FP && x < H_ACTIVE + H_FP + H_SYNC;
assign vs = y >= V_ACTIVE + V_FP && y < V_ACTIVE + V_FP + V_SYNC;
```

This is the same timing generator as R8's test pattern, which already
worked on the board.

### 4.2 Placing and scaling the picture

The GPU's screen is 128×128. Each of its pixels is shown as a 5×5 square,
so the picture is 640×640, and it is centred: x from 320 to 959, y from 40
to 679. Around it is black.

To know which GPU pixel to show at `x`, the obvious sum is
(x − 320) ÷ 5. Dividing by 5 takes a lot of logic in hardware, so scanout
avoids it with two more small counters. `sub_x` counts 0, 1, 2, 3, 4 along
the picture; each time it wraps, the GPU column `col` steps by one. Down
the frame, `sub_y` and `row` do the same once per line:

```systemverilog
if (!in_x)                   begin sub_x <= '0; col <= '0; end
else if (sub_x == SCALE - 1) begin sub_x <= '0; col <= col + 1; end
else                         sub_x <= sub_x + 1;
```

Outside the picture they are held at 0, so they start fresh at x = 320 and
y = 40.

### 4.3 From a byte to a colour

The display buffer stores the screen as PICO-8 does: two pixels per byte,
the left one in the low four bits, 64 bytes per row. So the byte for
(`col`, `row`) is at row × 64 + col ÷ 2. Multiplying by 64 and dividing
by 2 are just moving bits, so the address is wiring:

```systemverilog
assign raddr = {row, col[6:1]};                 // row x 64 + col / 2
```

and `col[0]` picks which half of the byte. That 4-bit number is a colour
index, and two lookups turn it into a colour:

1. The frame's **display palette** (`disp_pal`, 16 entries of 4 bits,
   which `FLIP` saved with the frame) maps it to one of PICO-8's 16
   colours. This is how a game fades the screen without redrawing it.
2. A fixed table gives that colour's red, green and blue, 8 bits each:
   PICO-8's palette, the same values as the reference model's
   `pf8_palette.h`.

The DisplayPort controller wants each colour at the top of a 12-bit field:
red in bits 35–28, green in 23–16, blue in 11–4, and zeros below
([R8, 6.2](research/r8-video-on-the-board.md#62-pixel-format)).

### 4.4 Keeping everything in step

Each step takes a clock: the RAM answers one clock after it is given an
address, the palette lookup is stored in a register, and so is the final
colour. So a pixel's colour comes out three clocks after the counters
reached it. If hsync, vsync and data-enable left straight away, the picture
would arrive three pixels late against them.

So they wait too: each goes through the same three registers (`hs1`,
`hs2`, then `hsync`). This is called a **pipeline**: several pixels are on
their way through at once, each one stage further on, and everything that
belongs to one pixel travels together.

Two more outputs:

- `video_on` (from a register the ARM side sets) turns the picture black
  without stopping the timing, so the screen never loses the signal.
- `frame_end` is a one-clock pulse at the start of line 680, when the last
  line of the picture has been read. The display buffer uses it
  ([6.3](#63-the-swap)).

## 5. Two clocks

### 5.1 Why two

Everything until now ran on one 100 MHz clock. Video can't: it must run at
exactly 74.25 MHz, or the screen receives the wrong number of frames a
second. The GPU stays at 100 MHz. On the board, a clock-making block (an
**MMCM**) makes the 74.25 MHz from the 100 MHz
([R8, 6.3](research/r8-video-on-the-board.md#63-timing-and-the-pixel-clock)).

Each part of the design lives in one **clock domain**: all its registers
change on the same clock. The GPU and the display buffer's write side are
in the 100 MHz domain; scanout and the buffer's read side are in the pixel
clock's.

### 5.2 What goes wrong between clocks

A register needs its input to be steady for a moment around the clock edge
([GPU guide, 2.3](gpu-hardware.md#23-the-clock)). Within one domain the
timing tools make sure of that. Between two unrelated clocks nobody can:
sooner or later a signal from the other domain changes just as the edge
arrives. The register may then settle to 0 or 1 late, or hover in between
for a while: **metastability**. Worse, if several bits cross together, some
may be caught before a change and some after, giving a value that never
existed.

Simulation can't show this, because a simulated register is never in
between. It has to be prevented by design.

### 5.3 Three safe ways across

Every signal that crosses between the clocks uses one of these:

- **Two flip-flops in a row**, for a single bit that changes rarely (like
  `video_on`). If the first one is caught mid-change, it has a whole clock
  to settle before the second takes it. Never for several bits that must
  agree.
- **A toggle**, for an event. The sending side flips a wire (0 to 1, or 1
  to 0) each time the event happens; the receiving side passes it through
  two flip-flops and notices when it differs from the value before. One
  bit, changing rarely, so the two flip-flops are safe.
- **A RAM with two ports on two clocks.** The FPGA's block RAMs are built
  for it: one side writes on its clock, the other reads on its own.

Several bits that must agree (the bank number and the 64-bit palette in
[6.3](#63-the-swap)) cross a different way: they are held steady, and a
toggle says when they may be read.

## 6. The display buffer

### 6.1 Tearing

`FLIP` copies a frame into the display buffer in a quarter of a
millisecond. Scanout spends 14 ms of every 16.7 reading the picture out of
it. If there were one buffer, a `FLIP` would usually land while the picture
is being read: the top of that video frame would show the old frame and the
bottom the new one. When things move, the join shows as a line across the
screen: **tearing**.

### 6.2 Two banks

So the buffer has two banks of 8 KB, in one 16 KB RAM: the top address bit
picks the bank. The GPU always writes the **back** bank; scanout always
reads the **front** bank. When a finished frame is waiting in the back
bank, the two swap, but only in the blank lines after the picture, and
never while the GPU is halfway through a copy. Scanout then always shows
whole frames.

The GPU knows nothing of this: it still writes "the display buffer". The
buffer watches two things the GPU already gives out:

- a write means a copy has started;
- `flips` changing means it has finished. `FLIP` sets the new palette and
  adds one to `flips` in the same clock, after its last write.

### 6.3 The swap

![The swap handshake: at line 680 scanout flips req; two flip-flops later the GPU side swaps the banks if a finished frame is waiting and flips ack; two flip-flops later the pixel side takes the new front bank and palette](img/video-swap.svg)

1. At line 680, `frame_end` flips the `req` toggle.
2. On the GPU side, `req` passes through two flip-flops. When it is seen
   to change, the buffer counts a video frame. As soon as no copy is under
   way, if a frame has finished since the last swap (`flips != shown`), it
   swaps: `front` changes, the frame's palette is kept in `front_pal`, and
   `shown` records which frame is now on screen. Swap or not, it then flips
   `ack`.
3. On the pixel side, `ack` passes through two flip-flops. When it is seen
   to change, the pixel side copies `front` and `front_pal`. They changed
   before `ack` did and won't change again until the next request, so all
   65 bits are steady when read.

The whole exchange usually takes a few clocks. If a copy is under way when
`req` arrives, step 2 waits for it to end, and the new frame is swapped in
then. A copy always takes about 0.25 ms (`FLIP` never stops part-way),
and the blank lines before the next picture starts last 2.4 ms, so the
swap still lands in time. If two frames finish between swaps, only the
newer is shown. Nothing tears.

The first design did not wait: if a copy was under way at the end of the
picture, it skipped the swap until the next frame. A test that timed every
`FLIP` to cross the end of the picture ([7.3](#73-the-tests)) showed what
that meant: nothing was ever shown. A game whose frames happen to finish
at that moment, frame after frame, would freeze on screen.

`shown` and the video frame count are kept on the GPU side, where the ARM
side will read them (P2) to pace the game at one frame per video frame.

### 6.4 Taking the GPU out of its buffer

Until now the display buffer was inside `pf8_gpu`. Now the GPU has a write
port for it instead (`disp_we`, `disp_addr`, `disp_wdata`), and whoever
uses the GPU supplies the buffer:

- `pf8_gpu_single` wraps the GPU with M2's one-clock buffer. The GPU's own
  test bench and FPGA check use it, and so does the console (M3), so all
  their tests are unchanged.
- The video path uses `pf8_dispbuf`.

## 7. Testing

### 7.1 A bench with two clocks

`video_tb` ([`video_tb.cpp`](../hw/video/tb/video_tb.cpp)) runs the GPU,
the display buffer and scanout together
([`pf8_video_sim.sv`](../hw/video/tb/pf8_video_sim.sv)). Earlier benches
had one clock and simply toggled it. This one keeps a clock of its own, in
units chosen so both clocks fit exactly: the GPU's clock changes every 297
units and the pixel clock every 400, and 400 : 297 is exactly
100 : 74.25. At each step the bench moves to whichever clock changes next.

The bench can also stop the pixel clock. Simulating video is slow (1.24
million pixel clocks a frame), so while the bench only wants the GPU to
draw, the pixel clock stands still.

### 7.2 What it checks

On every pixel clock, once it has found the start of a frame (the first
data-enable after vsync), the bench works out for itself where the pixel
should be and checks hsync, vsync and data-enable against 720p, and that
blanking is black. Its model is written separately from scanout's, so a
mistake in one shows against the other.

For each picture it keeps, it checks that:

- everything outside the 640×640 square is black;
- each 5×5 block is one colour, and one of PICO-8's 16, taken from the
  reference model's `pf8_palette.h`;
- the 128×128 frame read back from the blocks is the one the reference
  model drew (its display buffer through its display palette).

It runs in two ways:

- **Stepped**: frame by frame, the bench sends a frame's commands with the
  pixel clock stopped, waits for the GPU to finish, then runs the pixel
  clock until the buffer shows that frame (`shown` catches up), captures
  one whole video frame and checks it.
- **Free-running**: the pixel clock never stops and the bench sends
  commands as fast as the GPU takes them, so `FLIP`s finish anywhere in the
  picture. Every captured picture must be one whole frame the reference
  model drew, never an older one than the last. The bench also counts the
  `FLIP`s that finished while the picture was being read, and fails if
  there were none, since then the test would prove nothing. Option `-L`
  holds each `FLIP` until scanout reaches a chosen line, to aim copies at
  the moment of the swap.

Whole pictures are queued as they finish, and checked from the queue, so
the bench can go on ticking (while it waits for a line, say) without a
picture being overwritten before it is checked. An early version checked
the picture in place, and a picture half written over by the next one
looked exactly like a tear.

### 7.3 The tests

| Test | What |
|---|---|
| `video_cls`, `_palette`, `_rect`, `_spr`, `_glyph`, `_map`, `_draw_random` | M2's test traces, every frame shown and checked (all 16 colours appear) |
| `video_game_start`, `video_game_120` | the game's first 3 frames; frames 0, 60 and 120 |
| `video_off` | `video_on` low: the timing goes on, the picture is black |
| `video_clock_fast`, `video_clock_slow` | the pixel clock 2.5% faster and slower, so nothing relies on the exact ratio |
| `video_no_tears` | free-running, 6 video frames of the game: about 50 `FLIP`s land mid-picture |
| `video_no_tears_swap` | free-running, with every `FLIP` held until line 675 so its copy crosses the end of the picture; every frame of the `cls` trace is a new colour, so any mix of two shows, and most pictures must show a new frame |
| `video_no_tears_end` | the same with each `FLIP` held until line 600, so it finishes long before the end of the picture and the swap happens at once |

All 15 run in about 80 seconds (`ctest -L video`).

### 7.4 Breaking it on purpose

A test that passes proves little until it has been seen to fail. As in M2
and M3, each of these bugs was put in by hand, one at a time, and a quick
set of the video tests run (rect, palette, off, the game's start, the fast
clock and the three tearing tests):

| Bug | Caught by |
|---|---|
| Front porch 111 instead of 110 | all of them (timing) |
| Data-enable one clock early | all (timing) |
| hsync one clock late | all (timing) |
| The two pixels of a byte swapped | the picture tests |
| The picture one pixel to the right | the picture tests |
| Rows 6 lines tall | the picture tests |
| Colour 11 the old PICO-8 green (`00E436`) | the game, palette and free-running tests |
| The display palette ignored | `video_palette` |
| `video_on` ignored | `video_off` |
| The low four bits of a colour not zero | all |
| `frame_end` a line early | `video_no_tears_end` |
| The swap allowed during a copy | `video_no_tears_swap` |
| The swap skipped, not delayed, during a copy | `video_no_tears_swap` |
| The GPU writes the front bank | the picture tests |
| The palette not taken at the swap | the picture tests |
| The banks never swap | the picture tests |
| The pixel side ignores `ack` | the picture tests |

Three of these got through at first, and the tests grew because of them:

- **The swap during a copy** got through `video_no_tears`. Its `FLIP`s land
  at random, so a copy rarely crossed the moment of the swap, in a part of
  the screen that changes. `-L` aims them there, and
  `video_no_tears_swap` was added. Running it on the hardware as it was
  then found the design fault in [6.3](#63-the-swap).
- **The swap skipped instead of delayed** was that design fault; the test
  that found it now guards it.
- **`frame_end` a line early** changes only the last line of the bottom
  row, and in the game that row is ground that never changes, while in
  `video_no_tears_swap` the swap waits for the copy anyway.
  `video_no_tears_end` makes the swap happen at once, with a trace whose
  every row changes.
## Appendix A. Glossary

- **Back porch**, **front porch**: the blank gaps after and before a sync
  pulse.
- **Bank**: one of the display buffer's two 8 KB halves.
- **Blanking**: the part of each line and frame with no picture.
- **Clock domain**: the registers that all change on one clock.
- **Data-enable** (de): high while the pixel sent is part of the picture.
- **Display palette**: the 16 entries saved with each frame that map its
  colour indices to the colours shown.
- **Frame**: one whole picture; 60 a second here.
- **Live video**: pixels fed to the DisplayPort controller from the FPGA as
  they are made, not read from memory.
- **Metastability**: a register caught by a change at its clock edge,
  settling late or hovering between 0 and 1.
- **MMCM**: a block in the FPGA that makes new clocks from a clock.
- **Pipeline**: work split into steps one clock each, with several items
  in flight, each a step further on.
- **Pixel clock**: one tick per pixel sent; 74.25 MHz for 720p.
- **Scanout**: reading a frame from memory in screen order and sending it
  as video.
- **Sync** (hsync, vsync): pulses marking a new line and a new frame.
- **Tearing**: one video frame showing parts of two drawn frames.
- **Toggle**: a wire flipped once per event, to pass the event between
  clocks.
- **720p**: 1280×720 at 60 frames a second, CEA-861 timing.

## Appendix B. Files

| File | What |
|---|---|
| [`hw/video/rtl/pf8_scanout.sv`](../hw/video/rtl/pf8_scanout.sv) | scanout ([4](#4-scanout)) |
| [`hw/video/rtl/pf8_dispbuf.sv`](../hw/video/rtl/pf8_dispbuf.sv) | the two-clock, two-bank display buffer ([6](#6-the-display-buffer)) |
| [`hw/video/tb/pf8_video_sim.sv`](../hw/video/tb/pf8_video_sim.sv) | GPU, buffer and scanout together, for the bench |
| [`hw/video/tb/video_tb.cpp`](../hw/video/tb/video_tb.cpp) | the test bench ([7](#7-testing)) |
| [`hw/video/CMakeLists.txt`](../hw/video/CMakeLists.txt) | the bench's build and the tests |
| [`hw/gpu/rtl/pf8_gpu_single.sv`](../hw/gpu/rtl/pf8_gpu_single.sv) | the GPU with M2's one-clock buffer ([6.4](#64-taking-the-gpu-out-of-its-buffer)) |
