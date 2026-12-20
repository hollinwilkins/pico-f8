# Milestone 3: the whole console in simulation

Status: designed and reviewed; P1–P6 done, waiting for the owner's check-in at the end of M3. The check-in
after M2 and research [R7](../research/r7-console-cpu.md) came first
(*from user*); this design follows from them. Everything below is *from
Claude, tentative* unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases](#3-phases)
  - [3.1 P1: the CPU, its RAM and the loader](#31-p1-the-cpu-its-ram-and-the-loader)
  - [3.2 P2: the GPU and frame timing](#32-p2-the-gpu-and-frame-timing)
  - [3.3 P3: the SDK on RISC-V and the game](#33-p3-the-sdk-on-risc-v-and-the-game)
  - [3.4 P4: .pf8 carts](#34-p4-pf8-carts)
  - [3.5 P5: the whole game](#35-p5-the-whole-game)
  - [3.6 P6: FPGA build check](#36-p6-fpga-build-check)
- [4. Design](#4-design)
  - [4.1 What the console is made of](#41-what-the-console-is-made-of)
  - [4.2 Memory map](#42-memory-map)
  - [4.3 Registers](#43-registers)
  - [4.4 The bus and waiting](#44-the-bus-and-waiting)
  - [4.5 Reset and loading](#45-reset-and-loading)
  - [4.6 Frame timing and buttons](#46-frame-timing-and-buttons)
  - [4.7 The cart format](#47-the-cart-format)
  - [4.8 The SDK on the console](#48-the-sdk-on-the-console)
  - [4.9 Testing](#49-testing)
  - [4.10 Files and build](#410-files-and-build)
- [5. Investigations](#5-investigations)
- [6. Open questions](#6-open-questions)

## 1. Goal

*From user:* run the whole console in simulation: the RISC-V processor,
the SDK and the GPU, with the game loaded as a `.pf8` cart.

Done when:

1. The game, built for RISC-V and packed as a `.pf8` cart, runs on the
   simulated console with M1's input log, and all 948 frames match M1's
   frame hashes.
2. Every frame the console's GPU draws also matches the C reference model
   run on the same command words, as in M2.
3. The whole console (CPU, RAMs, GPU) builds for the FPGA at 100 MHz, or
   at 50 MHz if it cannot ([2](#2-decisions-this-milestone-starts-from)).
4. The hardware is explained in a new guide,
   `docs/console-hardware.md`, written like
   [`gpu-hardware.md`](../gpu-hardware.md) for a reader new to the subject.

![The test bench loads a .pf8 cart and an input log; CV32E40P runs the game and drives the GPU through MMIO registers; frames are compared with M1's](img/m3-console-sim.svg)

## 2. Decisions this milestone starts from

- *From user:* CV32E40P (RV32IMF) and pinned xPack GCC
  ([R3](../research/r3-riscv-core.md)).
- *From user:* the SDK has its own math functions; both builds use
  `-ffp-contract=off`.
- *From user:* the GPU is only a GPU; carts, loading and the address map
  belong to the SDK, the PS or the console around the GPU.
- *From user*, at the check-in after M2:
  - The sprite sheet, map and flags travel as sections of the `.pf8` cart;
    the SDK uploads them to the GPU at start-up.
  - When the GPU's command FIFO is full, the CPU's store waits in hardware
    until there is room; the SDK just writes.
  - Research doc R7 comes before the design.
  - Program RAM and the cart buffer are 128 KB each, in UltraRAM (16 of the
    chip's 64 blocks; no block RAM. This said 8 until R7 measured it: a
    block holds 4 096 words, so a 128 KB RAM of 32-bit words takes 8).
- *From user* (M3-Q5, after R7): the CPU's FPU is pipelined deeper so
  the whole console runs at 100 MHz on one clock. If that cannot be made
  to work, one 50 MHz clock for everything instead
  ([R7, section 12](../research/r7-console-cpu.md#12-open-questions)).
- *From user* (M3-Q6, at the design review): the desktop build also takes
  its assets from a `.pf8` cart, an assets-only one built without the
  RISC-V compiler, read from a separate file when the program starts
  ([4.8](#48-the-sdk-on-the-console)).
- *From research* ([R7](../research/r7-console-cpu.md)):
  - Reset must *fall*: start high, go low, go high again.
  - Hardware divide and square root work; no `-mno-fdiv`.
  - The core simply waits while its bus holds `gnt` low.
  - The game needs no C library: start-up code, a linker script and
    `memset`/`memcpy` are enough. It needs 19 KB of program RAM and 256
    bytes of stack.
  - The game on the core sends the same GPU words as the desktop build.
  - UltraRAM is built through Vivado's `xpm_memory_tdpram` macro, which
    Verilator cannot read, so the RAM has a separate simulation body.
  - Three FPU stages, distributed through the unit, meet 100 MHz with
    0.16 ns to spare, on the core alone.
  - Core plus GPU should simulate at about 1.7 frames a second if the
    frame timer skips idle time (*estimated*).

## 3. Phases

In order. Each phase ends with its tests passing, a section of the guide
written, and a check-in.

| Phase | Status | Where |
|---|---|---|
| P1 the CPU, its RAM and the loader | Done: 4 tests pass; 10 hardware mutations caught | `hw/console/`, `sdk/console/`, `cmake/RiscV.cmake` |
| P2 the GPU and frame timing | Done: 8 tests pass; 9 more hardware mutations caught | `hw/console/`, `hw/gpu/tb/gpu_check.h` |
| P3 the SDK on RISC-V and the game | Done: the first 120 frames match M1's hashes, in 53 s | `sdk/console/`, `cmake/Pf8Game.cmake`, `hw/console/tests/` |
| P4 `.pf8` carts | Done: 6 cart tests pass, the game runs from its cart; 4 more mutations caught | `sdk/`, `tools/`, `hw/console/` |
| P5 the whole game | Done: all 948 frames match M1's hashes; the busiest frame uses 10.9% of a 60 fps frame | `hw/console/tests/` |
| P6 FPGA build check | Done: meets 100 MHz with 0.432 ns to spare; 12.2% of the LUTs, 16 of 64 UltraRAM | `hw/console/fpga/` |

### 3.1 P1: the CPU, its RAM and the loader

- The console's top module, `pf8_console.sv`: CV32E40P with three
  distributed FPU stages, program RAM, the bus, and the registers that do
  not involve the GPU (seed, cycles, debug text, exit, bad-access count)
  ([4.1](#41-what-the-console-is-made-of)).
- The program RAM module with its simulation body
  ([4.10](#410-files-and-build)).
- The loader port and reset sequence ([4.5](#45-reset-and-loading)).
- The test bench, `console_tb`, loads a flat binary through the loader
  port and runs it.
- Small test programs, built by CMake with the xPack GCC: RAM loads and
  stores of every size and alignment, the R7 divide/square root test, and
  the registers ([4.9](#49-testing)).
- Guide: the CPU, the bus, memory and reset.

Done. Beyond the plan: the cart buffer's RAM is already in place (P4 adds
the cart itself), and the start-up code has an exception handler that ends
a program with `EXIT = 0xE000_0000 + mcause`, tested by `console_trap`. The
bench takes the expected exit code and bad-access count (`-x`, `-b`).
Tests: `console_ram`, `console_fpu`, `console_regs`, `console_trap`; ten
bugs put in by hand were all caught, two only after an address-line check
was added ([guide, 9.3](../console-hardware.md#93-breaking-it-on-purpose)).

### 3.2 P2: the GPU and frame timing

- Connect `pf8_gpu`: the command, read-back and status registers, with
  waits on a full FIFO and an empty read-back FIFO
  ([4.4](#44-the-bus-and-waiting)).
- The frame timer, `FRAME_WAIT` and the button latch
  ([4.6](#46-frame-timing-and-buttons)).
- `console_tb` checks the GPU the M2 way: every word the GPU receives also
  goes to the reference model, and the two are compared at every `FLIP`.
- Test programs: a flood of commands that fills the FIFO, a `VRAM_READ`
  round trip, and the frame timer in both modes.
- Guide: registers, waiting, and frame timing.

Done. The flood test sends 2 000 rectangles rather than 10 000 commands:
the FIFO fills just as well, in 3 seconds instead of 39. The comparison
code moved from `gpu_tb.cpp` to `hw/gpu/tb/gpu_check.h`, shared by both
benches. Fast mode first waited for two idle cycles in a row; no test
needed that, so the bench now checks instead that the GPU's idle flag never
drops without a new word, and the guard is gone
([guide, 9.3](../console-hardware.md#93-breaking-it-on-purpose)).

### 3.3 P3: the SDK on RISC-V and the game

- The SDK's console runtime: start-up code, linker script, the port
  functions on the registers, `mem.c`, and the frame loop
  ([4.8](#48-the-sdk-on-the-console)).
- CMake builds the game for RISC-V when the xPack GCC is present
  (`scripts/setup.sh` fetches it).
- In this phase the game's assets are still linked into the program, as
  on the desktop; P4 moves them into the cart.
- Test: `console_game`, the first 120 frames of M1's play-through, checked
  against M1's frame hashes and the reference model.
- Guide: how a frame flows from the game's C code to pixels.

Done. `console_game` passes: all 120 frames match the reference model and
M1's hashes. It simulates 18.6 million cycles in 53 seconds (about 154 000
cycles per frame, close to R7's estimate of 150 000), so it stays in the
every-build tests. The game for the console is 19 442 bytes. A wrong seed
fails at frame 0; reading the buttons a frame late fails at frame 40, the
first frame with a button pressed.

### 3.4 P4: .pf8 carts

- The format, in a header shared by every program that reads or writes it
  ([4.7](#47-the-cart-format)), with a small C library: checksum, checks,
  finding a section.
- `tools/pf8cart`: builds a cart from the game's asset files, with or
  without the game's RISC-V ELF, and prints a cart's contents. `pf8asset` gains raw
  outputs for the sprite sheet, map and flags, and its generated asset C
  file goes away.
- The cart buffer in the console; the bench's loader reads a `.pf8`,
  checks it, and loads it the way the PS will.
- The SDK takes its assets from the cart, on the console and on the
  desktop ([M3-Q6](#2-decisions-this-milestone-starts-from)). M1's desktop
  tests must still pass unchanged: same frames, same trace.
- Tests: carts built and read back; broken carts refused (bad magic, bad
  checksum, a section past the end, code too big for RAM); the game run
  from its cart.
- Guide: carts and loading.

Done. `pf8cart.c` has no C library calls, so the same file builds for the
PC and for RISC-V; `console_cart` runs the loader's checks on the core
itself. The game's code shrank from 19 442 to 9 690 bytes now that its
assets live in the cart (20 324 bytes in all). M1's desktop tests pass
unchanged. Beyond the plan:

- The loader also refuses a cart whose entry point is outside `CODE`, or
  whose `CODE` or `BSS` is not on a 4-byte boundary, and two `BSS`
  sections ([guide, 7.2](../console-hardware.md#72-what-the-loader-checks)).
- `pf8cart info --console` runs the loader's checks; the build runs it on
  every console cart, so a cart the console would refuse fails the build.
- The checksum works four bits at a time with a 16-entry table: bit by
  bit, checking an 81 KB cart took the core millions of cycles.
- The bench takes `--cart-first`, loading the cart buffer before program
  RAM. With only one order, a leak from one RAM's loading into the other
  is hidden in whichever is loaded last; `console_cart` and
  `console_cart_first` together catch both
  ([guide, 9.3](../console-hardware.md#93-breaking-it-on-purpose)).
- The game test's cycle limit is now 400 000 per frame instead of 4
  billion in all, so a game that crashes fails in minutes, not hours.

### 3.5 P5: the whole game

- `console_game_full` (label `long`): all 948 frames.
- CPU and GPU cycles per frame, reported the way M2 reported the GPU's.
- Guide: the numbers.

Done. `console_game_full` (label `long`) plays all 948 frames, about 140
million cycles, in six and a half minutes, and checks them against M1's
hashes. The bench counts, per frame, the cycles the CPU runs, the cycles it
waits for the GPU's registers and the cycles the GPU is busy; for that the
console gained two outputs only a bench needs, `cpu_wait_gpu` and
`cpu_wait_frame`. *Measured*: the CPU runs 5 972 cycles a frame on
average, the GPU is busy 145 761, and the busiest frame takes 180 923 from
tick to tick, 10.9% of a 60 fps frame at 100 MHz. The GPU's numbers are
M2's to within 2 cycles. Both game tests now fail if a frame takes more than
1 666 667 cycles (`--budget`). Details and a chart:
[guide, 9.4](../console-hardware.md#94-what-a-frame-costs).

### 3.6 P6: FPGA build check

- The RAM's UltraRAM body; the whole console built out of context for the
  KV260 at 100 MHz, as M2 did for the GPU. Answers
  [M3-I8](#5-investigations).
- If it misses 100 MHz: *from user*, one 50 MHz clock instead; the
  reason is written down here.
- Guide: the console on the FPGA.

Done, at 100 MHz: no fallback needed. *Measured* (Vivado 2026.2, out of
context): 0.432 ns to spare, hold 0.022 ns; 14 305 LUTs (12.2%), 5 358
flip-flops, 7 DSPs, 18 block RAMs (the GPU's), 16 UltraRAM blocks. The
first build missed by 0.539 ns, and two changes brought it in
([guide, 10.3](../console-hardware.md#103-how-fast-it-can-run)):

- The build now tells Vivado that the clock port is driven by a global
  clock buffer (`HD.CLK_SRC`), as it will be on the board. Without it,
  Vivado timed the RAMs' clock as arriving 2 ns before the core's.
  *Measured*: +0.211 ns.
- *From Claude:* the core's clock gate is a wire, in simulation and on
  the FPGA (`rtl/cv32e40p_clock_gate.sv`). The gate only saves power,
  stopping the core while it sleeps and the FPU while it idles, and the
  console needs neither. On the FPGA it was a second clock buffer that
  made the core's clock 1.1 ns late. Every console test, the 948-frame
  game included, passes with the wire, in exactly the same number of
  cycles. *Measured*: +0.432 ns.

Vivado's Explore directives were also tried and did worse (+0.097 ns),
so the build uses the defaults. The slowest path is now inside the FPU,
between two of its pipeline stages. It may move when M5 builds the
console into the full design; if it fails there, M3-Q5's 50 MHz fallback
still stands.

## 4. Design

### 4.1 What the console is made of

![pf8_console: CV32E40P's instruction and data ports go to pf8_bus, which decodes the address to program RAM, the cart buffer or pf8_mmio; pf8_mmio passes words to and from pf8_gpu; a loader outside writes both RAMs and the seed while the core is in reset; buttons come from outside; frames come out of the GPU](img/m3-console-blocks.svg)

| Block | What it is | New in M3? |
|---|---|---|
| CV32E40P | The CPU, from the submodule, with our copy of its FPU wrapper (`PipeConfig` `DISTRIBUTED`, 3 stages) | Configured here |
| `pf8_bus.sv` | Sends each request from the core's two ports to the right block, and passes back the answer | Yes |
| `pf8_ram2p.sv` | A two-port RAM with byte writes; program RAM and the cart buffer are two copies | Yes |
| `pf8_mmio.sv` | The registers, the frame timer and the button latch | Yes |
| `pf8_gpu.sv` | The GPU, unchanged from M2 | No |
| `pf8_console.sv` | Wires them together, with the loader port | Yes |

Everything is SystemVerilog, our own, kept short. The GPU's Calyx core is
the only generated part. One clock, `clk`, at 100 MHz.

### 4.2 Memory map

| Address | Size | What | Core may |
|---|---|---|---|
| `0x0000_0000` | 128 KB | Program RAM: code, data, stack | Fetch, read, write |
| `0x1000_0000` | 64 bytes used | Registers ([4.3](#43-registers)) | Read, write |
| `0x2000_0000` | 128 KB | Cart buffer: the whole `.pf8` file | Read |

Anything else is a **bad access**: a read gives 0, a write is dropped, and
the `BAD_ACCESS` counter goes up. CV32E40P has no bus-error input, so a
counter is the simplest way to notice; the test bench fails any run that
ends with it above 0. The instruction port may only fetch from program
RAM.

The architecture draft already put program RAM at 0 and registers at
`0x1000_0000`; the cart buffer at `0x2000_0000` is new.

### 4.3 Registers

All 32-bit, at `0x1000_0000` plus:

| Offset | Name | Access | What it does |
|---|---|---|---|
| `0x00` | `GPU_CMD` | Write | Pushes a command word into the GPU's FIFO. Waits while the FIFO is full |
| `0x04` | `GPU_READ` | Read | Pops a `VRAM_READ` word. Waits while there is none |
| `0x08` | `GPU_STATUS` | Read | Bit 0: GPU idle. Bit 1: command FIFO full. Bit 2: read-back FIFO empty |
| `0x0C` | `GPU_FLIPS` | Read | Frames the GPU has finished |
| `0x10` | `BUTTONS` | Read | Buttons latched at the last frame tick: player 0 in bits 0–7, player 1 in bits 8–15 |
| `0x14` | `FRAME` | Read | Frame ticks since reset |
| `0x18` | `FRAME_WAIT` | Read | Waits for the next frame tick, then returns `FRAME` |
| `0x1C` | `SEED` | Read | Random seed, set by the loader |
| `0x20` | `CYCLES` | Read | Clock cycles since reset (low 32 bits; wraps after 43 s) |
| `0x24` | `DEBUG_CHAR` | Write | One character of debug text |
| `0x28` | `EXIT` | Write | Ends a test program with this code. On the board it will be passed to the PS (M5) |
| `0x2C` | `BAD_ACCESS` | Read | Bad accesses since reset |

Unused offsets are bad accesses. A register that waits does so by holding
`gnt` low ([4.4](#44-the-bus-and-waiting)), so the SDK never polls.

### 4.4 The bus and waiting

The core's two ports speak **OBI**
([R7, 3](../research/r7-console-cpu.md#3-tools-and-how-the-experiments-run)):
the core raises `req` with an address; the block raises `gnt` when it
accepts; for a read, `rvalid` and the data follow one cycle later. Every
block answers in exactly one cycle once it has granted, so `pf8_bus` only
has to remember, for each port, which block it granted last, to pick
whose data to return.

The RAMs grant at once. Three registers can hold `gnt` low:

- `GPU_CMD` while the command FIFO is full: *from user*, a store to a full
  FIFO waits (R7 checked the core simply waits, [M3-I2](#5-investigations)).
- `GPU_READ` while the read-back FIFO is empty. The SDK reads only after
  sending a `VRAM_READ`, so the words always come.
- `FRAME_WAIT` until the next tick.

While a request waits, the core is stopped; nothing else needs to happen.
Instruction fetches go on a separate port to RAM port A, so they never
wait behind the data port.

### 4.5 Reset and loading

The console has a **loader port** for whatever loads the game: the test
bench now, the PS on the board in M5. It can write either RAM a word at a
time, set `SEED` and the core's start address, and hold the core in reset.

1. The console's reset starts high, falls, and rises again (R7: flip-flops
   reset on the falling edge). The core stays in reset afterwards, held by
   the loader.
2. The loader checks the cart ([4.7](#47-the-cart-format)), clears program
   RAM, writes the `CODE` section into it, writes the whole cart into the
   cart buffer, and sets `SEED` and the start address.
3. The loader releases the core, which starts at the cart's entry point.

While the core is in reset the loader uses RAM port B, the core's data
port, so the RAM needs no third port. The cart buffer's port A is the
loader's alone. Clearing all of program RAM means `.bss` starts at zero
with no help from the program; the start-up code does not clear it again.

### 4.6 Frame timing and buttons

The game runs one frame per **frame tick**:

- **Timed mode** (the FPGA): a tick every 1 666 667 cycles, 60 per second
  at 100 MHz. In M4 the tick will come from the video output instead.
- **Fast mode** (simulation): a tick as soon as the CPU is waiting in
  `FRAME_WAIT` and the GPU is idle. The game cannot tell the difference,
  but a frame costs about 150 000 cycles to simulate instead of 1 666 667
  ([R7, 8](../research/r7-console-cpu.md#8-simulation-speed-m3-i4)).

A parameter picks the mode; the timed mode's period is a parameter too, so
a test can check it with a short period.

Buttons come into the console as 16 wires. At each tick they are copied
into `BUTTONS`, so they stay the same for the whole frame. The bench
drives the wires from M1's input log: before tick `n` it puts frame `n`'s
byte on them. The console's frame loop is "wait for a tick, then run one
frame", so frame `n` sees the buttons from the log's frame `n`, as on the
desktop.

If a frame takes longer than a tick, the next tick ends the wait at once
and a frame is skipped, as PICO-8 does. The game's frames take under 1% of
a tick ([R7, 7](../research/r7-console-cpu.md#7-the-game-on-the-core-m3-i5)),
so this cannot happen in our tests; fast mode cannot skip at all.

### 4.7 The cart format

The architecture draft's format, made exact for version 1. All numbers
little-endian.

```
header, 32 bytes
  0   magic        "PF8\0"
  4   version      u16    1
  6   flags        u16    0 (reserved)
  8   entry        u32    the core's start address
  12  section_cnt  u32
  16  crc32        u32    CRC-32 (as zlib) of every byte after the header
  20  total_size   u32    the whole file, header included
  24  reserved     8 bytes of zero
section table: section_cnt entries of 16 bytes
  type u32, load_addr u32, size u32, offset u32
section data, each section starting on a 4-byte boundary
```

| Type | Value | Contents | In M3 |
|---|---|---|---|
| `CODE` | 1 | Flat RV32 image (`.text`, `.rodata`, `.data`), loaded at `load_addr` | Yes |
| `BSS` | 2 | Size only: the zeroed area after `CODE` | Yes |
| `GFX` | 3 | Sprite sheet, 8 KB | Yes |
| `MAP` | 4 | Map cells | Yes |
| `FLAGS` | 5 | 256 sprite flags | Yes |
| `FONT` | 6 | Custom font | Later |
| `MUSIC`, `SFX` | 7, 8 | Sound | M6 |
| `EXTRA` | 9 | Data for a PICO-8-style address | Later |
| `META` | 15 | Title text | Yes |

The loader refuses a cart if: the magic or version is wrong, the checksum
or total size does not match, the file is over 128 KB, any section runs
past the end of the file, `CODE` and `BSS` do not fit in program RAM, or
there is not exactly one `CODE` section. (P4 added a few more; the full
list is in the [guide, 7.2](../console-hardware.md#72-what-the-loader-checks).) A cart with no `CODE` is still a
valid cart: the desktop build uses one, with only the assets in it; the
console's loader is what demands code. Unknown types are ignored, so
newer carts still load. Only `load_addr` of `CODE` and `BSS` means
anything to the loader; asset sections are left to the SDK.

The definitions live in one header, `sdk/include/pf8cart.h`, with the
checks in `sdk/src/pf8cart.c`. The cart tool, the test bench's loader, the
SDK (on the console and the desktop), and later the PS all use the same
code.

### 4.8 The SDK on the console

New files in `sdk/console/`, from R7's experiments:

- `crt0.S`: stack pointer, FPU on (`mstatus.FS`), call `main`.
- `link.ld`: everything in program RAM from address 0; stack at the top.
- `runtime.c`: the port functions on the registers, and `main`:
  `pf8__startup(SEED)`, then for ever: wait for a tick, run one frame.
- `mem.c`: `memset`, `memcpy`, `memmove`, `memcmp`.

Built with `-march=rv32imf_zicsr -mabi=ilp32f -O2 -ffp-contract=off
-fno-math-errno -nostdlib`, plus `-lgcc`.

**Assets.** Today the SDK finds them through `pf8_game_assets`, a
structure in a generated C file linked into the game. That becomes a port
function, `pf8_port_assets()`. On the console it walks the cart's section
table in the cart buffer and points at the `GFX`, `MAP` and `FLAGS`
sections there; nothing is copied into program RAM, which saves the game
about 10 KB of it (8 KB sprite sheet, 2 KB map, 256 bytes of flags). On the desktop, *from user*
([M3-Q6](#2-decisions-this-milestone-starts-from)), the build makes an
assets-only cart with `pf8cart` (no RISC-V compiler needed) and puts it
beside the program, `hedgehog.pf8` next to `hedgehog`. The desktop runtime
reads it into memory at start-up: from `--cart FILE` if given, otherwise
the file named after the program, next to it. A missing or broken cart
stops the program with a message. The same SDK code walks it. Either way the SDK uploads the same bytes
with the same commands, so the command words stay identical.

### 4.9 Testing

`console_tb` is one Verilator test bench for every console test:

```
console_tb <cart or .bin> [-i input.log] [-n frames] [-f frames-out]
           [-w words-out] [-c max-cycles] [--timed]
```

- It loads the program through the loader port; a `.bin` is loaded as a
  bare `CODE` section, for P1–P3 before carts exist.
- It checks every frame the M2 way: each word pushed into the GPU's FIFO
  is also given to the reference model, and the two are compared at every
  `FLIP` (VRAM, display buffer, palette, errors). The comparison code is
  moved out of `gpu_tb.cpp` into a shared file, so both benches use it.
- A run fails on a mismatch, on `BAD_ACCESS` above 0, on a non-zero
  `EXIT`, or at the cycle limit.

Tests, all in `ctest`:

| Test | What it checks | When |
|---|---|---|
| `console_ram` | Byte, halfword and word loads and stores at every alignment, both ends of RAM | Every build |
| `console_fpu` | R7's 20 000 divisions and square roots give hash `caf2cae2` | Every build |
| `console_regs` | Every register; bad accesses counted; the timed mode's tick with a short period | Every build |
| `console_gpu_flood` | 10 000 commands as fast as the CPU can send them: the FIFO fills, nothing is lost | Every build |
| `console_gpu_read` | `VRAM_WRITE` then `VRAM_READ` of 4 096 bytes, compared on the core | Every build |
| `cart_*` | The cart library and tool: round trip, every refusal in [4.7](#47-the-cart-format) | Every build |
| `console_cart` | The cart buffer holds the cart; writes to it are bad accesses | Every build |
| `console_game` | First 120 frames from the game's cart, against M1's hashes | Every build, if it takes under about a minute; otherwise fewer frames |
| `console_game_full` | All 948 frames | `long` |

The test programs are in `hw/console/tests/sw/`; CMake builds them with
the console SDK's `crt0.S` and `link.ld`.

### 4.10 Files and build

```
hw/console/
  rtl/        pf8_console.sv  pf8_bus.sv  pf8_mmio.sv  pf8_ram2p.sv
              cv32e40p_fp_wrapper.sv   (copy; one line changed, marked)
  tb/         console_tb.cpp
  tests/      CMakeLists.txt, sw/*.c (test programs)
              cv32e40p_clock_gate.sv   (ours: no gate; P6)
  fpga/       build.sh  build.tcl  pf8_ram2p_xpm.sv
sdk/console/  crt0.S  link.ld  runtime.c  mem.c
sdk/include/pf8cart.h, sdk/src/pf8cart.c
tools/pf8cart.c
cmake/riscv.cmake   (finds the xPack GCC; pf8_add_game also makes <game>.pf8)
```

`pf8_ram2p.sv` is the plain SystemVerilog body that Verilator reads. The
FPGA build reads `pf8_ram2p_xpm.sv` instead, which has the same ports and
uses `xpm_memory_tdpram` with UltraRAM. Both read in one cycle and keep
their output unchanged on a write ("no change"), so the simulation body
behaves like the FPGA's.

If the xPack GCC is missing, CMake skips the RISC-V targets and the
console tests with a message, so the desktop build still works alone. The
desktop's assets-only cart needs only the host compiler.

The folder is `hw/console/`, not `hw/cpu/` as the overview planned: it
holds the whole console, of which the CPU is one part.

## 5. Investigations

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| M3-I8 | The whole console built for the FPGA at 100 MHz | The core alone had 0.16 ns to spare ([R7, 10](../research/r7-console-cpu.md#10-the-core-on-the-fpga-m3-i7)); if the whole console misses, everything runs at 50 MHz | Answered in P6: it meets 100 MHz with 0.432 ns to spare ([3.6](#36-p6-fpga-build-check)) |

M3-I1 to M3-I7 were answered by
[R7](../research/r7-console-cpu.md#1-question-and-short-answer).

## 6. Open questions

None open. M3-Q6 is answered
([section 2](#2-decisions-this-milestone-starts-from)).
