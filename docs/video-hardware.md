# The pico-f8 video hardware: a guide for newcomers

Status: covers all of milestone 4: video timing, scanout and the
two-clock display buffer, tested in simulation (sections 3–7); the board
design, the programs on the ARM side, checking frames on HDMI, and the
whole game at 60 fps on the board (sections 8–12).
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
- [8. The board design](#8-the-board-design)
  - [8.1 What is in it](#81-what-is-in-it)
  - [8.2 Clocks and resets](#82-clocks-and-resets)
  - [8.3 The registers](#83-the-registers)
  - [8.4 Testing it in simulation](#84-testing-it-in-simulation)
  - [8.5 Size and timing](#85-size-and-timing)
- [9. The ARM side](#9-the-arm-side)
  - [9.1 Reaching the hardware](#91-reaching-the-hardware)
  - [9.2 Switching the screen, and switching it back](#92-switching-the-screen-and-switching-it-back)
  - [9.3 `pf8-video`](#93-pf8-video)
  - [9.4 `pf8-play`: one frame per video frame](#94-pf8-play-one-frame-per-video-frame)
- [10. Checking frames on HDMI](#10-checking-frames-on-hdmi)
  - [10.1 What the KVM sees](#101-what-the-kvm-sees)
  - [10.2 What it cannot see](#102-what-it-cannot-see)
  - [10.3 The frames checked](#103-the-frames-checked)
- [11. The whole game at 60 fps](#11-the-whole-game-at-60-fps)
- [12. Setting up the board](#12-setting-up-the-board)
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
and [`pf8_dispbuf.sv`](../hw/video/rtl/pf8_dispbuf.sv). Sections 8–12
put them on the board; [section 12](#12-setting-up-the-board) is the
short version of how to run it all.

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
## 8. The board design

Sections 3 to 7 built and tested the video path in simulation. This
section puts it on the KV260, together with the GPU and a way for the ARM
side to talk to them.

### 8.1 What is in it

Two modules, so that everything except what only Vivado knows can be
simulated:

- [`pf8_board_core.sv`](../hw/board/rtl/pf8_board_core.sv): the board's
  registers ([8.3](#83-the-registers)), the GPU, the display buffer and
  scanout, with the AXI port, both clocks and the live video signals as its
  ports.
- [`pf8_board.sv`](../hw/board/rtl/pf8_board.sv), the top: the PS (as a
  block design that [`build.tcl`](../hw/board/fpga/build.tcl) makes, the
  same way as R8's), the MMCM that makes the pixel clock, and the core.

The PS reaches the registers through `M_AXI_HPM0_FPD`, a 128-bit port,
and a SmartConnect that turns it into the 32-bit AXI4-Lite port the
registers have (R8 found the port must stay 128 bits on this board:
[R8, 5.2](research/r8-video-on-the-board.md#52-the-port-is-128-bits-wide)). Linux sees the register window
at `0xA000_0000` as a UIO device named `pf8`
([`pf8.dts`](../hw/board/fpga/pf8.dts)).

### 8.2 Clocks and resets

- **100 MHz** (`pl_clk0`, from the PS): the registers, the GPU and the
  GPU's side of the display buffer.
- **74.25 MHz**, the pixel clock: made from `pl_clk0` by an MMCM (100 ×
  37.125 / 4 / 12.5), through a global clock buffer. Scanout and the
  display buffer's pixel side run on it.
- The pixel side is held in reset while the MMCM is not **locked** (has
  not settled on its new clock). `locked` also reaches the `STATUS`
  register through two flip-flops ([5.3](#53-three-safe-ways-across)).
- `CONTROL` bit 1 holds the GPU, and the display buffer's GPU side, in
  reset. Each game starts with it, so it starts from a clean GPU without
  reloading the FPGA. While held, `GPU_FREE` reads 0 and words written to
  `GPU_CMD` are dropped and counted.

One Vivado detail. The PS block's own constraint says `pl_clk0` is
96.97 MHz: the nearest that the PS's settings, as Vivado assumes them, make
to 100. On the board the clock is really 100 MHz
([R8, 4.2](research/r8-video-on-the-board.md#42-vivados-idea-of-the-pl-clock)), so
`build.tcl` redefines the clock at 10 ns and Vivado times the design
against the real, stricter period.

### 8.3 The registers

[`pf8_board_regs.sv`](../hw/board/rtl/pf8_board_regs.sv), at offsets from
`0xA000_0000`. (Milestone 5 added the console's registers after these, from
`0x30`, and new `CONTROL` bits: see the [console-on-board
guide, 3.3](console-on-board.md#33-the-new-registers).)

| Offset | Name | Access | Meaning |
|---|---|---|---|
| 0x00 | `ID` | read | `0x50463842`, "PF8B" |
| 0x04 | `CYCLES` | read | 100 MHz clock cycles |
| 0x08 | `CONTROL` | read/write | bit 0 video on; bit 1 hold the GPU in reset |
| 0x0C | `STATUS` | read | bit 0 pixel clock locked; bit 1 GPU idle; bit 2 a read-back word is waiting |
| 0x10 | `VIDEO_FRAMES` | read | pictures scanout has finished |
| 0x14 | `GPU_FLIPS` | read | frames the GPU has finished |
| 0x18 | `GPU_SHOWN` | read | the `GPU_FLIPS` number of the frame on screen |
| 0x1C | `GPU_ERRORS` | read | malformed commands the GPU skipped |
| 0x20 | `GPU_FREE` | read | room in the command FIFO, in words (0–512) |
| 0x24 | `GPU_CMD` | write | one command word |
| 0x28 | `GPU_DROPPED` | read | words written to `GPU_CMD` with no room, and lost |
| 0x2C | `GPU_RB` | read | take one `VRAM_READ` word (0 if none is waiting) |

Other offsets read `0xDEADBEEF`.

**The ARM side never waits on the bus.** In M3 the CPU's store into a full
FIFO simply waited. An ARM core waiting inside the bus is different: if
the GPU ever stopped, the core would never finish its store and Linux
would freeze until a power cycle. So the registers always answer at once.
A word written with no room is dropped and counted in `GPU_DROPPED`, and
the programs read `GPU_FREE` and write at most that many words. The test
bench checks that nothing is ever dropped when they do.

AXI4-Lite in brief: a write is an address and its data, each with a
`valid`/`ready` handshake, answered on a third channel (B); a read is an
address answered with data (R). This slave takes the address and data of
a write together and one transaction at a time, which is all the
SmartConnect needs.

### 8.4 Testing it in simulation

`board_tb` ([`board_tb.cpp`](../hw/board/tb/board_tb.cpp)) drives
`pf8_board_core` over AXI the way the ARM side's programs do, with both
clocks running. In one test, `board_core`, it checks in turn:

1. the registers: `ID`, `CONTROL`'s byte writes, `CYCLES` counting,
   `STATUS` following `locked`, `0xDEADBEEF` elsewhere, and
   `VIDEO_FRAMES` counting one picture per 1/60 s;
2. a full FIFO: two 4 096-byte `VRAM_READ`s whose words the bench does
   not take stop the GPU; of 600 words written then, 512 are taken and 88
   dropped and counted; then every read-back word, taken through `GPU_RB`,
   must match the reference model's;
3. holding the GPU in reset: `GPU_FREE` reads 0, writes are dropped, and on
   release every counter is back at 0;
4. M2's `vram_read` trace, sent as `pf8-play` sends a game, checking its
   3 142 read-back words;
5. the game's first 121 frames, with every 20th captured from the video
   output and checked against the reference model. Just after the GPU
   finishes each frame, `GPU_SHOWN` must mostly still name an earlier one,
   because the swap waits for the end of the picture.

It shares the 720p checker and the picture-to-frame code with `video_tb`
([`video_check.h`](../hw/video/tb/video_check.h)). Eight bugs put in the
registers by hand: seven were caught at once; one of them (`GPU_SHOWN`
reading `GPU_FLIPS`) only after check 5 gained its last sentence; the
eighth (pushing into a full FIFO) changes nothing, because the FIFO
ignores a push when full.

### 8.5 Size and timing

*Measured* (Vivado 2026.2, `hw/board/build.sh fpga`, about 3 minutes):

| Part | LUTs | Flip-flops | Block RAM (36 Kb) |
|---|---|---|---|
| GPU (core and FIFOs) | 3 389 | 899 | 16 (VRAM) |
| display buffer | 46 | 236 | 4 |
| scanout | 81 | 78 | 0 |
| registers | 66 | 132 | 0 |
| SmartConnect | 674 | 639 | 0 |
| **whole design** | **4 296 (3.7%)** | **1 988 (0.8%)** | **20 (14%)** |

The GPU is as M2 measured it. Scanout and the display buffer's logic
together are about 130 LUTs. Timing is met with 2.36 ns to spare at 10 ns,
and hold timing with 0.012 ns.

## 9. The ARM side

The programs that drive the design run on the board's Linux. They are C
([`ps/`](../ps/)), cross-compiled on the development machine with
Ubuntu's `aarch64-linux-gnu-gcc` and linked statically. The board has no
compiler, and its C library is older than the development machine's;
static programs do not use the board's.

### 9.1 Reaching the hardware

- **Our registers**, through UIO: the overlay's `generic-uio` node makes a
  `/dev/uioN`, and `/sys/class/uio/uioN/name` reads `pf8`. The program
  finds it by name (the number depends on what else is loaded), maps it,
  and checks `ID`. Each register is then an ordinary 32-bit variable
  (`volatile`, so the compiler makes every read and write happen).
- **The DisplayPort controller**, through `/dev/mem`: its blender at
  `0xFD4A_A000` and its buffer manager at `0xFD4A_B000`.

Both need root.

### 9.2 Switching the screen, and switching it back

`live` saves the 21 controller registers it changes to
`/run/pf8-video.saved`, then makes R8's writes
([R8, 8.2](research/r8-video-on-the-board.md#82-the-register-writes)): the controller takes its
video clock and timing from the FPGA, takes stream 1 from the live input,
and blends no graphics over it. It saves only if there is no saved file
yet, so a second `live` never saves live settings over Linux's.

`restore` normally writes the saved values back. But Linux's display
driver sometimes re-enables the screen by itself, for instance after
blanking it, and while live that goes wrong: it takes the video clock back
and the picture tears
([R8, 9](research/r8-video-on-the-board.md#9-when-the-driver-steps-back-in)). *Measured* in M4 (M4-I3):
after such a re-enable, writing back the saved registers leaves the screen
dark, and so does writing back the graphics layer's settings the re-enable
also cleared (its colour matrix and format). The driver's own idea of the
screen is now wrong: it no longer sends the console's graphics at all,
even after another blank and unblank or a change of terminal. What does
work is starting the driver afresh, as at boot: **unbind** it from the
controller and **bind** it again
(`/sys/bus/platform/drivers/zynqmp-display/`). The console is back in
about 2 seconds. So `restore` checks whether the controller still has
exactly the settings `live` made; if not, it restarts the driver instead.

`pf8-video watch`, while it runs, does the opposite for the live picture:
if the driver has taken the screen back, it makes the switch again (as
does `pf8-play`, which switches whenever the screen is not live). The
picture is then right again, but the driver's state is still wrong, so a
later `restore` must restart it even though the settings are ours.
`live` leaves a second file, `/run/pf8-video.driver-changed`, when it
switches over a change the driver made, and `restore` restarts the driver
whenever that file is there. All three ways (a plain `live` and
`restore`; `watch` switching again, then `restore`; a re-enable between
two games, then `restore`) bring the console back.

### 9.3 `pf8-video`

| Command | What |
|---|---|
| `pf8-video` | the registers, and whether the screen is live |
| `pf8-video live` / `restore` | switch the screen ([9.2](#92-switching-the-screen-and-switching-it-back)) |
| `pf8-video watch [s]` | the counters twice a second, with the frame rate measured against `CYCLES` |
| `pf8-video bars` | PICO-8's 16 colours as bars, in a white frame |
| `pf8-video cmd W...` | send command words, in hex |
| `pf8-video reset`, `on`, `off` | the GPU reset, video on or off |

The first picture on HDMI (P2) was `pf8-video bars`:

![PICO-8's 16 colours as bars in a white frame, centred on the 1280×720 screen, as the KVM captured it](img/m4-bars-hdmi.jpg)

and the first hand-written commands, `pf8-video cmd 02000008 04000007
11020000 00140014 006b006b 40000000`: clear to colour 8, set colour 7,
fill a rectangle from (20, 20) to (107, 107), `FLIP`. On screen it starts
at x = 320 + 5 × 20 = 420, where it should.

### 9.4 `pf8-play`: one frame per video frame

`pf8-play <trace>` plays a recorded game. It resets the GPU, turns video
on and switches the screen, then for each frame:

1. waits until the frame before is on screen (`GPU_SHOWN`);
2. sends the frame's words, never more at a time than `GPU_FREE`;
3. waits for the GPU to finish it (`GPU_FLIPS`);
4. waits for it to reach the screen, and notes the video frame
   (`VIDEO_FRAMES`) it arrived on.

![Three video frames: at the end of each picture the display buffer swaps and the next game frame appears; just after each swap pf8-play sends the next frame, the GPU draws it in about 1.5 ms, and pf8-play waits for the next swap](img/board-play.svg)

Step 1 matters because the display buffer has one back bank
([6.2](#62-two-banks)). A `FLIP` sent before the frame before it is on
screen would copy over that finished frame, and it would never be seen.
Waiting for each frame to be shown also paces the game: one frame per video
frame, at the display's own rate.

Each frame should arrive one video frame after the one before. One that
arrives later is **late**: the frame before stayed up for two video
frames, and the game stuttered. `pf8-play` counts late frames and fails if
there are any. `-n N` plays only the first N frames and leaves the last of
them on screen, for the KVM check.

## 10. Checking frames on HDMI

### 10.1 What the KVM sees

The KVM (a GL-RM10) captures the KV260's HDMI output and gives a 1280×720
JPEG ([`scripts/kvm.sh`](../scripts/kvm.sh) `snap`).
[`scripts/kvm-frame.py`](../scripts/kvm-frame.py) checks it against the
reference frame: the desktop runtime's frames for the same recorded game.
It cannot simply read the colours back, because the KVM changes them in
three ways (all *measured*):

- **Limited range.** The KVM shows black as 16 and white as 235, not 0 and
  255, and its colours are a little more saturated than PICO-8's.
- **JPEG keeps brightness sharp and colour soft.** It stores brightness (Y)
  for every pixel but colour (Cb, Cr) only once per 2×2 pixels, and the
  capture softens colour further: a single GPU pixel's 5×5 block takes
  some of its neighbours' colour.
- **Converting to RGB clips.** Bright, saturated colours computed back
  into red, green and blue go past 255 and are cut off, which corrupts the
  brightness too.

So the script works in the JPEG's own Y, Cb and Cr, and compares each block
with the colour the KVM shows for that palette entry, measured from the
colour bars above. For each of the 16 384 blocks it averages the middle
3×3 pixels and requires:

- **brightness** within 20 of the reference pixel's colour (on the right
  frame, at most 12; against the frame before or after, about 145 at 30
  or more pixels);
- **colour** within 30 where the pixel and its eight neighbours are one
  colour (measured: at most 14), and within 100 elsewhere (at most 82 for
  a lone pixel among other colours);
- a black border round the 640×640 square.

### 10.2 What it cannot see

A first version, which picked each block's nearest colour and required
every pixel to match, failed about 60 pixels a frame on pictures that
were right. Each was a lone pixel: the yellow centre of a flower, a car's
window. Some of PICO-8's colours have almost the same brightness (2 and 8;
9 and 11; 12 and 14; 3, 4 and 5 within 12), and for a lone pixel, colour
is all that tells them apart, and the KVM keeps too little of it. A model
that predicts how the KVM mixes each pixel's colour with its neighbours'
did not help: the wrong colours then fitted as well as the right ones.

So the check proves less than "every pixel": it shows the board shows the
right frame, in the right place, with the right brightness everywhere and
the right colours wherever the KVM can see colour. It catches the frame
before or after (30 to 250 pixels wrong), swapped colour channels, the
console instead of the game, and a 3×3 patch of a colour with nearly the
same brightness. The exact colour of every pixel is checked in simulation
([7](#7-testing), [8.4](#84-testing-it-in-simulation)), and the board runs
the same design.

### 10.3 The frames checked

Frames 1, 2, 60, 120, 500 and 948 (the last), each played with
`pf8-play -n N` and captured: all pass, with brightness at most 12 off
and no late frames.

## 11. The whole game at 60 fps

*Measured* on the board, `sudo pf8-play /usr/local/share/pf8/game.trace`:

```
948 frames in 15.79 s: 947 video frames from the first to the last, 60.00 game frames a second
late frames: 0 (0 video frames without a new frame)
GPU time per frame, from the first word sent to FLIP done: mean 1.460 ms, worst 2.281 ms (frame 0)
GPU errors 0, words dropped 0
```

Every frame arrived exactly one video frame after the one before. The GPU
needs 1.5 ms of each 16.7 ms frame on average, including the time the ARM
side takes to write the words over AXI. `pf8-video watch` measures the
video rate against `CYCLES` at 59.97–59.99 frames a second, as R8 did.

**Hours of it** (M4-I2). [`scripts/board-soak.sh`](../scripts/board-soak.sh)
plays the game over and over and, after every play, checks the last frame
on HDMI through the KVM. *Measured,* in two runs:

- **The second run** (1 h 51 min, 365 plays, about 346 000 frames): every
  play at 60.00 fps with 0 late frames and 0 words dropped, and every last
  frame passed the HDMI check.
- **The first run** stopped after 1 h 39 min and 324 such clean plays:
  the board froze. It still answered ping, but not ssh or the serial
  console, and sent no picture, so it had to be power-cycled. Its kernel
  log was lost (the end of the system log on disk is zeros, never
  written). The last lines that were written show Ubuntu's automatic
  updates installing packages a minute before; the cause is not known.
  The power cycle also brought up a newer kernel, 6.8.0-1036, which the
  updates had installed earlier that day (R8 studied 6.8.0-1015). The
  second run was on the new kernel, with the serial console recorded
  throughout and the kernel's console messages turned up; it recorded
  nothing, because nothing went wrong.

So one freeze in about 3 ½ hours, unexplained. Automatic updates are now
turned off on the board ([12](#12-setting-up-the-board)), so the kernel
stays at 6.8.0-1036 and nothing installs in the background. M5 will run
the board for long stretches; it is noted there to watch for it again
([milestone 4, 5](planning/milestone4.md#5-investigations)).


## 12. Setting up the board

What the board needs, once, before any of this works (the board's own
setup, from [R4](research/r4-kv260-workflow.md), is assumed: Ubuntu 24.04,
`xmutil`, `ssh`):

1. **Boot at 720p.** The live input takes whatever timing scanout sends,
   but the DisplayPort link is set up by Linux at boot, for the mode Linux
   chooses. Without help it chooses the monitor's best mode (1440p on the
   KVM), and the link is then wrong for 720p. The kernel argument
   `video=DP-1:1280x720@60` makes Linux choose 720p. On the board's
   Ubuntu, add it to `LINUX_KERNEL_CMDLINE` in `/etc/default/flash-kernel`,
   run `sudo flash-kernel`, and reboot. `cat /proc/cmdline` shows it.
   ([R8, 8.1](research/r8-video-on-the-board.md#81-linux-at-1280720-first)
   and its Appendix B list exactly what was changed and how to undo it.)
2. **Check the console never blanks**:
   `cat /sys/module/kernel/parameters/consoleblank` must print 0, as it
   does by default on this board. A blank and unblank while live makes the
   driver take the screen back
   ([9.2](#92-switching-the-screen-and-switching-it-back)); if it is not 0,
   add `consoleblank=0` next to the `video=` argument.
3. **Turn off automatic updates** *(from user, after M4)*. Ubuntu
   installs updates by itself, including new kernels, and the switch to
   live video depends on the display driver in the kernel. The updates
   were also running a minute before M4's one freeze
   ([11](#11-the-whole-game-at-60-fps)). Done on the board on
   2026-12-20:
   ```
   # in /etc/apt/apt.conf.d/20auto-upgrades, both lines set to "0":
   #   APT::Periodic::Update-Package-Lists "0";
   #   APT::Periodic::Unattended-Upgrade "0";
   sudo systemctl disable --now apt-daily.timer apt-daily-upgrade.timer unattended-upgrades
   sudo snap refresh --hold       # snaps update themselves too, every 4 hours
   ```
   `sudo apt upgrade` and `sudo snap refresh` still work when run by hand.
   To undo: set both lines back to "1", `systemctl enable --now` the same
   three, and `sudo snap refresh --unhold`.
4. **Build and install** from the development machine:
   ```
   cmake --build --preset debug     # makes the GPU core's SystemVerilog and the game trace
   hw/board/build.sh fpga           # the bitstream and overlay (about 3 minutes)
   hw/board/build.sh ps             # the ARM side's programs
   hw/board/build.sh install        # all three to the board
   ```
5. **On the board**:
   ```
   sudo xmutil unloadapp; sudo xmutil loadapp pf8
   sudo pf8-video live
   sudo pf8-play /usr/local/share/pf8/game.trace
   sudo pf8-video restore
   ```

`xmutil loadapp` loads the bitstream into the FPGA and adds the overlay's
UIO device, in under a second. The design stays loaded until another is
loaded or the board restarts.

## Appendix A. Glossary

- **Back porch**, **front porch**: the blank gaps after and before a sync
  pulse.
- **Bank**: one of the display buffer's two 8 KB halves.
- **Blanking**: the part of each line and frame with no picture.
- **Clock domain**: the registers that all change on one clock.
- **AXI4-Lite**: the simple form of the ARM side's bus protocol: one
  32-bit read or write at a time, each with a handshake.
- **Data-enable** (de): high while the pixel sent is part of the picture.
- **Display palette**: the 16 entries saved with each frame that map its
  colour indices to the colours shown.
- **Frame**: one whole picture; 60 a second here.
- **Late frame**: a game frame that reached the screen a video frame (or
  more) after it should have, so the one before stayed up twice as long.
- **Limited range**: video colours squeezed into 16–235 instead of 0–255;
  how the KVM shows them.
- **Lock** (of an MMCM): the moment its new clock is steady; the
  `locked` output.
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
- **SmartConnect**: Xilinx's AXI interconnect block; here it turns the
  PS's 128-bit port into our 32-bit AXI4-Lite one.
- **Sync** (hsync, vsync): pulses marking a new line and a new frame.
- **Tearing**: one video frame showing parts of two drawn frames.
- **UIO**: Linux's "userspace I/O": a device file through which a program
  maps a hardware register window into its memory.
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
| [`hw/video/tb/video_check.h`](../hw/video/tb/video_check.h) | the 720p checker and picture-to-frame code both benches share |
| [`hw/board/rtl/pf8_board_regs.sv`](../hw/board/rtl/pf8_board_regs.sv) | the registers ([8.3](#83-the-registers)) |
| [`hw/board/rtl/pf8_board_core.sv`](../hw/board/rtl/pf8_board_core.sv) | registers, GPU, buffer and scanout ([8.1](#81-what-is-in-it)) |
| [`hw/board/rtl/pf8_board.sv`](../hw/board/rtl/pf8_board.sv) | the top: the PS, the MMCM and the core |
| [`hw/board/tb/board_tb.cpp`](../hw/board/tb/board_tb.cpp), [`hw/board/CMakeLists.txt`](../hw/board/CMakeLists.txt) | the board bench and its test ([8.4](#84-testing-it-in-simulation)) |
| [`hw/board/fpga/build.tcl`](../hw/board/fpga/build.tcl), [`pf8.dts`](../hw/board/fpga/pf8.dts) | the Vivado build and the overlay |
| [`hw/board/build.sh`](../hw/board/build.sh) | builds the design and the programs, and installs them ([12](#12-setting-up-the-board)) |
| [`ps/pf8_board.c`](../ps/pf8_board.c), [`.h`](../ps/pf8_board.h) | the programs' shared code: UIO, sending words, switching the screen ([9](#9-the-arm-side)) |
| [`ps/pf8_video.c`](../ps/pf8_video.c), [`ps/pf8_play.c`](../ps/pf8_play.c) | `pf8-video` and `pf8-play` |
| [`ps/CMakeLists.txt`](../ps/CMakeLists.txt), [`aarch64-linux.cmake`](../ps/aarch64-linux.cmake) | their build, and the cross-compiling toolchain |
| [`scripts/kvm-frame.py`](../scripts/kvm-frame.py) | the HDMI frame check ([10](#10-checking-frames-on-hdmi)) |
| [`scripts/board-soak.sh`](../scripts/board-soak.sh) | the game over and over, every last frame checked ([11](#11-the-whole-game-at-60-fps)) |
