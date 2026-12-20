# Milestone 2: the GPU subset in simulation

Status: designed and reviewed; P1–P7 done; waiting for the owner's check-in. Research doc
[R6](../research/r6-gpu-building-blocks.md) came first (*from user*); this
design follows from it. M2-I4 was answered in P7. Everything below is *from
Claude, tentative* unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases](#3-phases)
  - [3.1 P1: harness, command reader, CLS and FLIP](#31-p1-harness-command-reader-cls-and-flip)
  - [3.2 P2: draw state and rectangles](#32-p2-draw-state-and-rectangles)
  - [3.3 P3: VRAM_WRITE and VRAM_READ](#33-p3-vram_write-and-vram_read)
  - [3.4 P4: sprites, text and the map](#34-p4-sprites-text-and-the-map)
  - [3.5 P5: random and malformed commands](#35-p5-random-and-malformed-commands)
  - [3.6 P6: the whole game](#36-p6-the-whole-game)
  - [3.7 P7: FPGA build check](#37-p7-fpga-build-check)
- [4. Design](#4-design)
  - [4.1 What the GPU is made of](#41-what-the-gpu-is-made-of)
  - [4.2 Reading commands](#42-reading-commands)
  - [4.3 Draw state](#43-draw-state)
  - [4.4 The shared drawing loop](#44-the-shared-drawing-loop)
  - [4.5 Commands with loops of their own](#45-commands-with-loops-of-their-own)
  - [4.6 Number sizes](#46-number-sizes)
  - [4.7 Testing against the reference model](#47-testing-against-the-reference-model)
  - [4.8 Files and build](#48-files-and-build)
- [5. Investigations](#5-investigations)
- [6. Open questions](#6-open-questions)
- [Appendix A. Memory blocks Calyx and Filament provide](#appendix-a-memory-blocks-calyx-and-filament-provide)
- [Appendix B. Every command in hardware](#appendix-b-every-command-in-hardware)

## 1. Goal

*From user:* build the GPU subset the game needs in Calyx and run it in
simulation, matching the reference model pixel for pixel.

Done when:

1. Every test trace, one per command plus random ones, runs on the
   simulated GPU and the reference model side by side with no difference
   in VRAM, the display buffer, the display palette or read-back data
   ([4.7](#47-testing-against-the-reference-model)).
2. All 948 frames of M1's recorded play-through match.
3. The GPU's cycles per frame are measured, and the busiest frame fits a
   60 fps frame at the assumed 100 MHz.
4. The hardware is explained in [`docs/gpu-hardware.md`](../gpu-hardware.md),
   a guide for a reader new to FPGA work, down to how one command becomes
   pixels.

![The test bench sends each command trace to both the simulated GPU and the C reference model, and compares them at every FLIP](img/m2-gpu-sim.svg)

## 2. Decisions this milestone starts from

- *From user:* GPU in Calyx via calyx-py; Filament only if measurements
  show a pipeline is needed
  ([R2](../research/r2-calyx-filament.md)).
- *From user:* the GPU is only a GPU: one command FIFO in, frames out.
- *From user:* M1's command encoding and drawing rules
  ([gpu-api.md](../gpu-api.md#command-encoding-first-version-subset)); the
  C reference model is the answer the hardware must match.
- *From user:* research doc R6 came before this design.
- *From user:* install Vivado now, during M2, rather than waiting for M4.
- *From user:* Claude builds and documents all of the GPU; the owner reads
  the documents. So every part needs a written explanation a first-time
  reader can follow, down to how a command becomes pixels.
- *From user:* the hardware is explained in a separate guide,
  [`docs/gpu-hardware.md`](../gpu-hardware.md), written for someone new to
  FPGA development. It grows phase by phase and stays useful after M2.
- *From user:* the command FIFO, VRAM and display buffer are our own small
  SystemVerilog modules, not Calyx's memories or AMD's library blocks.
  Calyx and Filament have no block with a second port on another clock,
  which the FIFO and display buffer need
  ([Appendix A](#appendix-a-memory-blocks-calyx-and-filament-provide)).
- *From user*, during P3 (M2-Q1): one `VRAM_READ` reads at most 4 096
  bytes; a longer one is an error
  ([gpu-api.md](../gpu-api.md#command-encoding-first-version-subset)).
- *From user*, at P7: the FPGA build uses Vivado 2026.2 with the free
  BASIC licence tier. AMD's licence file mixes BASIC, ALVEO and untiered
  entries, and 2026.2 refuses to start with that mix (error
  `Common 17-3969`). Keep only the `License_Tier:BASIC` entries and the
  `Vivado_Basic_Package` line in `~/.Xilinx/Xilinx.lic`.
- *From research* ([R6](../research/r6-gpu-building-blocks.md)): the FIFO
  connection works; choosing a command costs about 2 cycles with tests on
  wires; drawing costs 3–5 cycles per pixel; a game frame needs about 10%
  of a 60 fps frame at 100 MHz; simulation slows as the design grows.

## 3. Phases

In order. Each phase ends with tests that pass against the reference model.

| Phase | Status | Where |
|---|---|---|
| P1 harness, command reader, `CLS`, `FLIP` | Done: 4 traces match | `hw/gpu/` |
| P2 draw state and rectangles | Done: 9 traces match | `hw/gpu/` |
| P3 `VRAM_WRITE` and `VRAM_READ` | Done: 13 tests match; read limit (M2-Q1) added | `hw/gpu/` |
| P4 sprites, text and the map | Done: 17 traces match; 9 mutations caught | `hw/gpu/`, `cmake/check_calyx_sv.py` |
| P5 random and malformed commands | Done: 100 random seeds match (4 every build, 96 labelled `long`); the 4 alone catch all 16 mutations tried | `hw/gpu/tests/traces.c`, `refmodel/pf8ref.c` |
| P6 the whole game | Done: all 948 frames match the model and M1's frame hashes; busiest frame 13.6% of the budget | `hw/gpu/CMakeLists.txt`, `hw/gpu/tests/game_full.cmake` |
| P7 FPGA build check | Done: meets 100 MHz (about 141 MHz); 3 141 LUTs, 890 flip-flops, 18 block RAMs | `hw/gpu/fpga/` |

### 3.1 P1: harness, command reader, CLS and FLIP

- Move R6's FIFO and RAM blocks into `hw/gpu/rtl/`, and add the GPU's top
  module, `pf8_gpu.sv` ([4.1](#41-what-the-gpu-is-made-of)).
- The Calyx core reads commands ([4.2](#42-reading-commands)) and runs
  `RESET`, `CLS` and `FLIP` ([4.5](#45-commands-with-loops-of-their-own));
  every other opcode is read and skipped for now.
- The test bench runs a trace on the GPU and the reference model side by
  side and compares them at every `FLIP`
  ([4.7](#47-testing-against-the-reference-model)).
- A trace tool writes the test traces, using the SDK's own packing code.
- Measures `FLIP`'s cost ([R6-I1](#5-investigations)).

### 3.2 P2: draw state and rectangles

- `CAMERA`, `SET_COLOR`, `PAL`, `PAL_RESET`, `PALT` set the draw state
  ([4.3](#43-draw-state)).
- The shared drawing loop ([4.4](#44-the-shared-drawing-loop)), first in
  its two rectangle modes: `RECTFILL` and `RECT`.
- Tests: rectangles at every edge case of R1-U1, U2 and U8, with the
  camera moved and the draw palette changed.

### 3.3 P3: VRAM_WRITE and VRAM_READ

- `VRAM_WRITE` takes its data words straight from the command FIFO and
  writes them to VRAM ([4.5](#45-commands-with-loops-of-their-own)).
- `VRAM_READ` reads VRAM into a second FIFO, the read-back FIFO, which the
  CPU will read in M3.
- Tests: uploads of every length 0–9 at odd addresses, and read-backs
  compared with the reference model's.

### 3.4 P4: sprites, text and the map

- The drawing loop's sprite mode: `SPR` with flips, transparency and
  sprites off the sheet's edge.
- Its glyph mode: `GLYPH` from the font in VRAM.
- `MAP`: a loop over map cells that runs the sprite mode once per cell
  ([4.5](#45-commands-with-loops-of-their-own)).
- Tests: each with the camera, palettes and transparency changed.

Changed in P4 (*from Claude, tentative*):

- **Two-way choices use a mux cell.** The Calyx compiler sometimes drops a
  continuous wire's driver when the wire has two guarded assignments
  (`w = c ? a`, `w = !c ? b`): the SystemVerilog reads the wire but nothing
  drives it, so it is always 0, and sprites drew from the sheet's first
  column. Every such choice is now one `std_mux` cell (`mux()` in
  `gpu.py`). A build check, `cmake/check_calyx_sv.py`, fails the build if
  the generated SystemVerilog reads a `std_wire` that is never driven.
- **`GLYPH` reads its font byte for every pixel,** the same three steps as
  `SPRITE` (read the source, read the screen, write), instead of once per
  row. One pixel path for both modes is simpler, and text is cheap enough
  either way ([4.5](#45-commands-with-loops-of-their-own)).
- **A `costs` trace and `gpu_tb -v`** measure each kind of drawing on its
  own (the numbers in 4.4 and 4.5).

### 3.5 P5: random and malformed commands

- Random traces: thousands of random commands with random arguments, each
  seed a test. They find the cases hand-written tests miss.
- Malformed commands: unknown opcodes, wrong argument counts, `VRAM_WRITE`
  lengths longer than their data. The GPU skips them and counts an error,
  like the reference model ([4.2](#42-reading-commands)).

Changed in P5 (*from Claude, tentative*):

- **One trace per seed, `fuzz_<seed>`:** 8 frames of 150 commands. About
  1 in 20 is malformed: a random opcode (a known one 3 times in 4), a
  random argument count (0–4, sometimes up to 255) and random arguments.
  About 1 in 20 is a `VRAM_WRITE` or `VRAM_READ` with a random address and
  a length that fits, doesn't fit by exactly one byte, or is random. The
  rest are well-formed drawing and draw-state commands with random flags,
  their coordinates mostly near the screen and sometimes at the 16-bit
  extremes. Commands go out as raw words, not through the SDK, so flag
  bits and argument values the SDK would never send are tested too.
- **Boundary values are common, not rare.** At first a `VRAM_READ` 1 byte
  over the limit was 1 in 100 of the too-long ones, and a GPU that allowed
  4 097 bytes passed. Now half of the too-long lengths are exactly one
  over, for both VRAM commands.
- **The reference model clips before it loops.** It used to visit every
  pixel a command names and drop the off-screen ones one at a time: a
  random `RECT` from −32 768 to 32 767 is 4 billion steps, and one fuzz
  seed took 84 s. Its rectangle, sprite and map loops now cover only the
  visible part (the clip rectangle moved by the camera) and only cells
  inside the map. No pixel changes; a seed takes 2 s. The model's
  `stat_pixels_tested` now counts on-screen pixels only, closer to what the
  hardware visits; M1's and R6's `pf8trace` numbers were measured before
  this and count a few more.
- **Long tests are opt-in.** `ctest --preset debug` (and `release`) skips
  tests labelled `long`; `ctest --preset debug-long` runs only those.

### 3.6 P6: the whole game

- The game's play-through trace, recorded from M1's input log, runs on the
  GPU. Every build runs its first 120 frames; all 948 run on request
  ([4.7](#47-testing-against-the-reference-model)).
- The test bench records cycles per frame, average and busiest, against
  the 60 fps budget ([R6 7.1](../research/r6-gpu-building-blocks.md#71-what-a-frame-of-the-game-costs)).
- The hardware guide ([`gpu-hardware.md`](../gpu-hardware.md)) is
  finished. Each earlier phase adds the parts it builds.

*Result* (*measured* in P6):

- The build records the trace itself: the desktop runtime replays M1's
  input log (`tests/replays/hedgehog.log`) headless with
  `--record-trace`, so the trace always matches the current game and SDK.
- All 948 frames match the reference model, and the frames the GPU
  displays match M1's stored frame hashes (`tests/replays/hedgehog.hashes`),
  the same check M1's replay test makes of the desktop build.
- Every build runs `gpu_game` (the first 120 frames, 16 s); `gpu_game_full`
  (all 948 and the hash check, about 2 minutes) is labelled `long`. Both
  fail if a frame keeps the GPU busy past the budget (`gpu_tb -b`,
  1 666 666 cycles: 60 fps at 100 MHz).

| Frames | Busy cycles per frame | Share of a 60 fps frame at 100 MHz |
|---|---|---|
| Frame 0 (start-up: uploads the sprite sheet, map, flags and font, then draws) | 226 985 | 13.6% |
| Frames 1–947, average | 145 759 | 8.7% |
| Frames 1–947, busiest | 179 581 | 10.8% |

R6 estimated about 137 000 on average and 159 000 at most
([R6 7.1](../research/r6-gpu-building-blocks.md#71-what-a-frame-of-the-game-costs)):
`FLIP` costs 24 593 where R6 guessed 20 000, and the map 88 000 where it
guessed 85 000. The GPU uses under a seventh of the frame at worst, so no
speed work is needed for this game.

### 3.7 P7: FPGA build check

Uses Vivado 2026.2, now installed (*from user*;
[section 2](#2-decisions-this-milestone-starts-from)). Can run alongside
any other phase.

- Build `pf8_gpu.sv` alone for the KV260's FPGA, asking for 100 MHz:
  does it meet the clock, and how much of the FPGA does it use
  ([M2-I4](#5-investigations))?
- Check that our FIFO and RAM blocks become the FPGA's block RAM.

*Result* (*measured* in P7 with Vivado 2026.2, `hw/gpu/fpga/build.sh`,
out of context, about 2 minutes):

| | Used | Of the chip |
|---|---|---|
| Worst setup slack at 10 ns | +2.917 ns: about 141 MHz possible | |
| LUTs | 3 141 (2 181 logic, 960 as memory) | 2.7% |
| Flip-flops | 890 | 0.4% |
| Block RAM tiles | 18 (VRAM 16, display buffer 2) | 12.5% |
| DSPs, UltraRAM | 0 | |

- **The RAM blocks become block RAM; the FIFOs don't.** `pf8_fifo` shows
  its oldest word without a clock edge (first-word fall-through), which
  block RAM can't do, so both FIFOs became LUTRAM: 960 LUTs, under 1% of
  the chip, and two block RAMs saved. *From Claude, tentative:* keep it;
  a block-RAM FIFO would need a one-cycle read and a word held in a
  register, which this budget doesn't need.
- **The display buffer needs `dont_touch` until M4.** Nothing reads it
  before scanout exists, so synthesis deleted it (16 block RAMs, not 18).
  The attribute on its instance in `pf8_gpu.sv` keeps it.
- **The worst path is the pixel write:** VRAM's output, through the
  half-byte merge, back into VRAM's input in one cycle (6.5 ns, half of it
  in the cascaded block RAMs). If a later design needs a faster clock,
  that is the step to split.
- The estimate in 2.1 of the guide (about 20 block RAMs, a few thousand
  LUTs) held.

## 4. Design

### 4.1 What the GPU is made of

![Inside pf8_gpu: the command FIFO feeds the Calyx core, which uses VRAM, writes the display buffer at FLIP, and puts read-back words in a second FIFO](img/m2-gpu-blocks.svg)

The GPU is one SystemVerilog module, `pf8_gpu`, holding five parts:

| Part | Made of | Job |
|---|---|---|
| Command FIFO | `pf8_fifo`, 32-bit words, 512 deep | The CPU's commands wait here |
| Calyx core | Calyx, from calyx-py | Reads commands, keeps the draw state, draws |
| VRAM | `pf8_ram`, 64 KB, one port | Sprites, map, flags, font and the screen ([layout](../architecture.md#video-memory-vram)) |
| Display buffer | `pf8_ram`, 8 KB | The last finished frame; only `FLIP` writes it |
| Read-back FIFO | `pf8_fifo`, 32-bit words, 1 024 deep | `VRAM_READ` results waiting for the CPU |

Its ports are what the rest of the console will use:

| Port | Direction | Used by |
|---|---|---|
| `cmd_push`, `cmd_data`, `cmd_full` | in, in, out | CPU (M3); the test bench now |
| `rb_pop`, `rb_data`, `rb_empty` | in, out, out | CPU reading `VRAM_READ` results |
| `idle` | out | High when the GPU has finished every command it was given |
| `disp_addr`, `disp_data` | in, out | Scanout reading the display buffer (M4) |
| `disp_pal` | out | The display palette, 16 × 4 bits, for scanout |
| `flips`, `errors` | out | Counters for the test bench |

VRAM, the display buffer and the read-back FIFO sit outside the Calyx core,
which reaches them through ports, as in R6. The display buffer has one port
for now. Scanout in M4 reads it on the video clock, so it gains a second
port on that clock then ([R6-I2](../research/r6-gpu-building-blocks.md#9-not-yet-answered)).

The base registers the architecture plans for each VRAM region are not in
M2: like the reference model, the GPU uses the default addresses as
constants. They arrive with the commands that change them.

### 4.2 Reading commands

The core runs one loop forever: read a header word, read its argument
words, run the command, repeat.

1. **Header.** Wait for the FIFO to have a word, then take it
   ([R6 5](../research/r6-gpu-building-blocks.md#5-reading-commands-from-the-fifo-m2-i1)).
   While waiting here with the FIFO empty, the core raises `idle`.
2. **Check.** Each opcode has a fixed argument count (`VRAM_WRITE` at
   least 2). An unknown opcode or a wrong count is an error: the core
   reads and throws away the command's argument words, adds one to
   `errors`, and goes back to 1. This matches the reference model.
3. **Arguments.** Up to three argument words go into registers `a0`–`a2`.
   `VRAM_WRITE` is the exception: only its address and length are read
   here; its data words stay in the FIFO for the command to take
   ([4.5](#45-commands-with-loops-of-their-own)).
4. **Choose.** One `if` per opcode, each testing a wire
   (`opcode == k`), not a condition group, which costs about 2 cycles
   ([R6 6](../research/r6-gpu-building-blocks.md#6-choosing-between-commands-m2-i2)).

### 4.3 Draw state

Registers inside the core, changed only by commands. All of them return to
their starting value on `RESET`.

| Register | Size | Start | Set by | Used by |
|---|---|---|---|---|
| Camera x, y | 2 × 16 bits, signed | 0, 0 | `CAMERA` | Shapes, sprites, map, text |
| Current colour | 4 bits | 6 (R1-U4) | `SET_COLOR` | `RECT`, `RECTFILL`, `GLYPH` |
| Draw palette | 16 × 4 bits | colour *i* → *i* | `PAL` (bit 8 = 0), `PAL_RESET` | Every drawn pixel |
| Screen palette | 16 × 4 bits | colour *i* → *i* | `PAL` (bit 8 = 1), `PAL_RESET` | Copied to the display palette by `FLIP` |
| Transparency | 16 bits | only colour 0 (bit 15) | `PALT`, `PAL_RESET` | Sprite pixels |
| Display palette | 16 × 4 bits | colour *i* → *i* | `FLIP` | Scanout (a port) |

A palette is one 64-bit register: entry *i* is bits 4*i* to 4*i* + 3, and
looking an entry up is a shift and a 4-bit slice. The clip rectangle is not
a register yet: no M2 command changes it, so every pixel is tested against
the whole screen.

### 4.4 The shared drawing loop

R6 found that every extra drawing loop makes simulation slower
([R6 8](../research/r6-gpu-building-blocks.md#8-tool-and-simulation-speed-m2-i3)),
so all drawing commands share one loop, the *walker*. A command sets up a
*job* and runs the walker; the walker visits every pixel of the job's
rectangle that is on the screen, row by row.

Changed in P2 (*from Claude, tentative*):

- The walker is a set of groups inside the core, not a separate Calyx
  component. A component would need VRAM passed to it by reference; groups
  in the core reach VRAM directly, and there is still only one loop.
- The walker clips the job to the screen before it starts, instead of
  visiting every pixel and dropping those off the screen. The result is the
  same (R1-U8), but a command can never take more than 16 384 pixels'
  time: a rectangle from −32 768 to 32 767 would otherwise take billions of
  cycles. `RECT` still decides its edges from the unclipped corners.

**The job:**

| Field | Meaning |
|---|---|
| Mode | `FILL` (`RECTFILL`), `OUTLINE` (`RECT`), `SPRITE` (`SPR`, `MAP`) or `GLYPH` |
| Edges | The rectangle's first and last column and row, camera already subtracted ([4.6](#46-number-sizes)) |
| Source x, y | `SPRITE`: the top-left pixel on the sprite sheet |
| Flip x, flip y | `SPRITE`: read the source backwards |
| Font row address | `GLYPH`: where the character's 8 rows start |

**Each pixel goes through the same steps:**

![One pixel: find the source colour, drop it if transparent or off the screen, recolour it with the draw palette, then read, merge and write the screen byte](img/m2-pixel-path.svg)

1. **Source colour.** `FILL`: the current colour. `OUTLINE`: the current
   colour on the rectangle's edge, nothing inside. `SPRITE`: read the
   sheet byte and take the pixel's half; nothing if the source is off the
   sheet. `GLYPH`: the current colour where the font row's bit is set
   (the row byte is read for every pixel; see P4's changes).
2. **Transparency.** `SPRITE` only: drop the pixel if its source colour is
   marked transparent. This comes before the palette, as in PICO-8.
3. **Screen position.** The camera is subtracted when the job is set up,
   and only on-screen pixels are visited (R1-U8).
4. **Draw palette.** Look up the colour's replacement.
5. **Write.** Read the screen byte, replace this pixel's half, write it
   back ([R6 7](../research/r6-gpu-building-blocks.md#7-cycles-per-pixel-m2-i2)).

Every pixel takes the same one-cycle steps, whatever the mode: read the
source (P4; unused outside `SPRITE`), read the screen, write the screen. A
dropped pixel goes through the same steps with the write turned off. Fixed
timing keeps the walker simple and lets Calyx schedule it without waiting.
P2's walker has the last two steps only: *measured*, 3 cycles a pixel and
3 a row (50 328 cycles for a full-screen `RECTFILL`); a one-pixel
rectangle takes 36 cycles from header to finish. P4's source read adds one
cycle a pixel: *measured*, a 128 × 128 sprite takes 66 712 cycles (about 4
a pixel), and an 8 × 8 sprite or one character 352 from header to finish.

### 4.5 Commands with loops of their own

| Command | Loop | Cycles (estimate, or *measured*) |
|---|---|---|
| `CLS` | Write `c | c << 4` to each of the screen's 8 192 bytes; one write per step | *measured* in P1: about 16 400 (2 per byte) |
| `FLIP` | Copy the 8 192 screen bytes to the display buffer (read, then write), then copy the screen palette to the display palette and add one to `flips` | *measured* in P1: 24 593 (3 per byte) ([R6-I1](#5-investigations)) |
| `MAP` | For each cell of the requested block: skip it if outside the map; read its sprite number; skip 0; if a layer mask is given, read the sprite's flags and skip it unless they match; otherwise run the walker's `SPRITE` mode for one 8 × 8 sprite | *measured* in P4: 87 962 for a screenful (16 × 16 cells, all drawn), about 344 a cell; about 10 a cell the layer mask skips, about 4 a cell off the screen |
| `GLYPH` (for comparison) | One 8 × 8 walker job per character | *measured* in P4: 352 a character; a screenful of text (32 × 21) 233 868, 14% of a 60 fps frame at 100 MHz |
| `VRAM_WRITE` | For each data word: take it from the command FIFO and write its bytes, low byte first, stopping at the length | *measured* in P3: about 15 per word |
| `VRAM_READ` | Read bytes four at a time into a word, low byte first; put each word in the read-back FIFO, waiting if it is full | *measured* in P3: about 21 per word; 34 for one byte |

The two VRAM loops cost about twice the estimates: each byte is its own
step (plus a cycle for the loop's test), and each word adds a few cycles to
take it from, or put it in, a FIFO. Neither matters to the frame budget:
the game uploads its font, sprites and map once at start-up, and reads VRAM
only one map byte at a time (`mget`, 34 cycles).

One `VRAM_READ` reads at most 4 096 bytes (`PF8G_VRAM_READ_MAX`), what the
read-back FIFO holds; a longer one is an error and sends nothing, in the
GPU and the reference model alike (*from user*, answer to M2-Q1 in P3; the
SDK splits longer reads). Before that, the length was any 32-bit number:
a read of 4 GB would have kept the GPU busy for nearly 4 minutes.

One difference from the reference model remains, by design: when the
read-back FIFO is full, the GPU waits for the CPU to read it, where the
model drops the data and counts an error. Two reads back to back can fill
it. The test bench gives the model a `VRAM_READ` only when the model's own
queue is empty, which makes the model wait as the GPU does
([4.7](#47-testing-against-the-reference-model)).

### 4.6 Number sizes

- Command coordinates are signed 16-bit. A sprite block can be 255 × 8 =
  2 040 pixels wide, so screen positions are computed in **18-bit**
  numbers: position (16 bits) plus offset (12 bits), minus the camera (16
  bits), never overflows 18 bits.
- Changed in P2 (*from Claude, tentative*): positions are kept in
  *offset* form, so every comparison is an unsigned one. A signed 16-bit
  coordinate *c* becomes *c* XOR `0x8000` (0–65 535, in the same order),
  and a screen position *s* (coordinate minus camera) becomes
  *s* + `0x10000`. The screen's columns 0–127 are then `0x10000`–`0x1007F`,
  and no position is ever below 1. The design first planned Calyx's signed
  primitives (`std_slt`, `std_signext` and others); offset form uses one
  kind of comparison throughout, so a signed and an unsigned compare can
  never be mixed up, and the screen test is one compare per edge.
- VRAM addresses are 16 bits and wrap, as in the reference model
  (`& 0xFFFF`).

### 4.7 Testing against the reference model

The test bench (`hw/gpu/tb/gpu_tb.cpp`) links the C reference model and runs
it side by side with the simulated GPU, so there are no expected-image files
to keep up to date:

1. It reads a command trace and sends each word to both: into the GPU's
   command FIFO, and into the reference model.
2. After each `FLIP` and each `VRAM_READ`, it waits until the GPU is
   `idle`, then compares all 64 KB of VRAM, the display buffer, the display
   palette and the `errors` count.
3. It reads the read-back FIFO the way the CPU will, one word whenever
   there is one (or, with `-r`, only every few cycles, so the FIFO fills
   and the GPU must wait), and compares each word with the model's.
4. On the first difference it stops and reports the frame, the last
   command, and the first differing address. It also writes both frames
   in the `pf8frame` format, which converts them to PNG.
5. It counts the GPU's cycles from each `FLIP` to the next; `-v` prints
   them for every frame. The `costs` trace gives each kind of drawing a
   frame of its own, so `gpu_tb costs.trace -v` measures them.

**Where traces come from:**

| Source | Tests |
|---|---|
| A trace tool (`hw/gpu/tests/traces.c`) that calls the SDK's packing code and writes the words to files | One small trace per command and edge case (P1–P4) |
| The same tool with a random seed | Random commands, including malformed ones (P5) |
| The desktop game, replaying M1's input log with `--record-trace` | The play-through (P6) |

**Two sizes of test** ([R6 8](../research/r6-gpu-building-blocks.md#8-tool-and-simulation-speed-m2-i3)):
every build runs the small traces, a few random seeds and the game's first
120 frames, which should take well under a minute together. The whole
948-frame play-through and many random seeds carry a `long` label and run on
request with `ctest --preset debug-long` (*measured* in P5: the 26 every-build
tests take 16 s, the 96 long fuzz seeds 26 s on 8 cores).

### 4.8 Files and build

| Path | Contents |
|---|---|
| `hw/gpu/core/*.py` | The Calyx core in calyx-py: command reader, draw state, walker, memory commands |
| `hw/gpu/rtl/` | `pf8_gpu.sv` (top), `pf8_fifo.sv`, `pf8_ram.sv` |
| `hw/gpu/tb/gpu_tb.cpp` | The side-by-side test bench |
| `hw/gpu/tests/traces.c` | The trace tool |
| `hw/gpu/CMakeLists.txt` | Builds it all and declares the tests |
| `cmake/Calyx.cmake` | The calyx-py → Calyx → Verilator build steps, moved from `hw/sim/` so both use them |
| `cmake/check_calyx_sv.py` | Fails the build if Calyx's SystemVerilog reads a wire nothing drives (P4) |

The build runs the same way as M1's smoke test: calyx-py writes Calyx, Calyx
writes SystemVerilog, Verilator builds the test bench, all as CMake build
steps. `hw/experiments/r6/` keeps its own copies of the blocks, so R6 can
still be rerun as written.

## 5. Investigations

| ID | Investigation | Status |
|---|---|---|
| M2-I1 | Connect a SystemVerilog FIFO to Calyx | Done: works, 4–6 cycles per word ([R6 5](../research/r6-gpu-building-blocks.md#5-reading-commands-from-the-fifo-m2-i1)) |
| M2-I2 | Cost of choosing commands and drawing pixels | Done: about 2 cycles to choose; 3–5 per pixel ([R6 6–7](../research/r6-gpu-building-blocks.md#6-choosing-between-commands-m2-i2)) |
| M2-I3 | Calyx, Verilator and simulation speed | Done: falls with design size; the whole play-through takes minutes ([R6 8](../research/r6-gpu-building-blocks.md#8-tool-and-simulation-speed-m2-i3)) |
| M2-I4 | Build for the FPGA: clock speed and size ([R2-I1](../research/r2-calyx-filament.md#9-not-yet-answered), [R2-I2](../research/r2-calyx-filament.md#9-not-yet-answered)) | Done in [P7](#37-p7-fpga-build-check): meets 100 MHz with 2.9 ns to spare (about 141 MHz); 2.7% of LUTs, 12.5% of block RAM |
| R6-I1 | Measure `FLIP`'s copy | Done in [P1](#31-p1-harness-command-reader-cls-and-flip): 24 593 cycles, 0.25 ms at 100 MHz; overlapping the read and write would save a third, not needed for the budget |

## 6. Open questions

None open. (M2-Q1, the limit on `VRAM_READ`'s length, was answered in P3:
4 096 bytes; see [4.5](#45-commands-with-loops-of-their-own).)

## Appendix A. Memory blocks Calyx and Filament provide

Checked at the M2 check-in (*from research*).

The GPU needs three memory blocks:

| Block | Who uses it | Needs |
|---|---|---|
| Command FIFO | The CPU writes words; the GPU reads them | Two sides, perhaps on different clocks; the GPU waits when it is empty |
| VRAM (64 KB) | Only the GPU | One port is enough |
| Display buffer (8 KB) | The GPU writes it at `FLIP`; scanout reads it at the video clock | Two ports on two different clocks |

*From research,* what Calyx and Filament provide:

- **Calyx** has single-port memories (`seq_mem_d1` and others) in its
  standard library. They fit VRAM but not the other two, which need a
  second port on another clock.
- **Calyx** also has a FIFO, written in Calyx itself, in its `queues`
  front end. It is meant to be called from other Calyx code, reports an
  error when empty instead of waiting, and has no side the CPU can write
  to, so it does not fit the command FIFO.
- **Filament** has no memories or FIFOs. Its library holds registers,
  delays and counters for fixed-timing pipelines.

## Appendix B. Every command in hardware

How each command of M1's set is handled; numbers and flags are in
[gpu-api.md](../gpu-api.md#command-encoding-first-version-subset).

| Command | Argument words | In hardware | Phase |
|---|---|---|---|
| `RESET` | — | Draw state back to its start ([4.3](#43-draw-state)) | P1 |
| `CLS` | — | Fill the screen ([4.5](#45-commands-with-loops-of-their-own)) | P1 |
| `FLIP` | — | Copy the screen and screen palette out ([4.5](#45-commands-with-loops-of-their-own)) | P1 |
| `CAMERA` | 1 | Set camera x, y | P2 |
| `SET_COLOR` | — | Set the current colour | P2 |
| `PAL` | — | Set one entry of the draw or screen palette | P2 |
| `PAL_RESET` | — | Both palettes back to *i* → *i*; only colour 0 transparent | P2 |
| `PALT` | — | Set the transparency mask | P2 |
| `RECTFILL`, `RECT` | 2 | Put the corners in order (R1-U2), then a walker job, `FILL` or `OUTLINE` ([4.4](#44-the-shared-drawing-loop)) | P2 |
| `VRAM_WRITE` | 2 + data | Write data words from the FIFO ([4.5](#45-commands-with-loops-of-their-own)) | P3 |
| `VRAM_READ` | 2 | Read into the read-back FIFO | P3 |
| `SPR` | 2 | Sheet position of sprite *n* is column *n* mod 16, row *n* / 16 (R1-U7); a walker job in `SPRITE` mode, *w* × 8 by *h* × 8 pixels | P4 |
| `GLYPH` | 2 | Font rows at `0x5600` + 8 × code; a walker job in `GLYPH` mode, 8 × 8 | P4 |
| `MAP` | 3 | A loop over cells, one `SPRITE` job per drawn cell ([4.5](#45-commands-with-loops-of-their-own)) | P4 |
