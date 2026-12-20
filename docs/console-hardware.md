# The pico-f8 console hardware: a guide for newcomers

Status: covers milestone 3's P1 (the CPU, the bus, program RAM, reset and
loading, the start-up code) and P2 (the GPU, its registers, frame timing
and buttons) and P3 (the SDK's console runtime, and the game running on
the console) and P4 (`.pf8` carts and how they are loaded) and P5 (the
whole game, and what a frame costs) and P6 (the whole console built for
the FPGA: it fits, and runs at 100 MHz). The design and its reasons are in
[milestone3.md](planning/milestone3.md); the research behind it in
[R7](research/r7-console-cpu.md). This guide explains how it works.

Contents

- [1. How to read this guide](#1-how-to-read-this-guide)
- [2. The console from the outside](#2-the-console-from-the-outside)
- [3. The CPU](#3-the-cpu)
  - [3.1 What a CPU core does](#31-what-a-cpu-core-does)
  - [3.2 CV32E40P](#32-cv32e40p)
  - [3.3 The FPU and its pipeline](#33-the-fpu-and-its-pipeline)
- [4. The bus](#4-the-bus)
  - [4.1 Two ports, one handshake](#41-two-ports-one-handshake)
  - [4.2 Deciding where a request goes](#42-deciding-where-a-request-goes)
  - [4.3 Bad accesses](#43-bad-accesses)
- [5. Memory](#5-memory)
- [6. Registers](#6-registers)
  - [6.1 Registers that wait](#61-registers-that-wait)
  - [6.2 Frame timing and buttons](#62-frame-timing-and-buttons)
- [7. Reset and loading](#7-reset-and-loading)
  - [7.1 The .pf8 cart](#71-the-pf8-cart)
  - [7.2 What the loader checks](#72-what-the-loader-checks)
  - [7.3 Where the game finds its assets](#73-where-the-game-finds-its-assets)
  - [7.4 Making and reading carts](#74-making-and-reading-carts)
- [8. Programs for the console](#8-programs-for-the-console)
  - [8.1 Start-up code](#81-start-up-code)
  - [8.2 The linker script](#82-the-linker-script)
  - [8.3 No C library](#83-no-c-library)
  - [8.4 How CMake builds a program](#84-how-cmake-builds-a-program)
  - [8.5 The SDK's runtime](#85-the-sdks-runtime)
  - [8.6 One frame, start to finish](#86-one-frame-start-to-finish)
- [9. Testing](#9-testing)
  - [9.1 The test bench](#91-the-test-bench)
  - [9.2 The test programs](#92-the-test-programs)
  - [9.3 Breaking it on purpose](#93-breaking-it-on-purpose)
  - [9.4 What a frame costs](#94-what-a-frame-costs)
- [10. On the FPGA](#10-on-the-fpga)
  - [10.1 The build](#101-the-build)
  - [10.2 How big it is](#102-how-big-it-is)
  - [10.3 How fast it can run](#103-how-fast-it-can-run)
  - [10.4 The clock gate that isn't](#104-the-clock-gate-that-isnt)
- [Appendix A. Glossary](#appendix-a-glossary)
- [Appendix B. Files](#appendix-b-files)

## 1. How to read this guide

This guide follows on from the [GPU guide](gpu-hardware.md). Its
[section 2](gpu-hardware.md#2-hardware-in-five-minutes) (wires, registers,
the clock, simulation) and
[section 4.1](gpu-hardware.md#41-reading-systemverilog) (reading
SystemVerilog) are assumed here. Unlike the GPU, the console has no Calyx:
everything new is plain SystemVerilog, short enough to read alongside this
guide.

## 2. The console from the outside

The console is everything the game runs on: a CPU that runs the game's
compiled C, the memory it runs from, the registers it talks to the world
through, and the GPU from M2. All of it is in one top module,
[`pf8_console.sv`](../hw/console/rtl/pf8_console.sv), on one 100 MHz
clock.

![pf8_console: CV32E40P's instruction and data ports go to pf8_bus, which decodes the address to program RAM, the cart buffer or pf8_mmio; pf8_mmio passes words to and from pf8_gpu; a loader outside writes both RAMs and the seed while the core is in reset; buttons come from outside; frames come out of the GPU](planning/img/m3-console-blocks.svg)

The GPU is M2's, unchanged: the console gives it command words through
its FIFO and takes `VRAM_READ` words from its read-back FIFO, both through
registers ([6.1](#61-registers-that-wait)).

To the CPU, everything is an address. The **memory map** says what is
where:

| Address | Size | What | The CPU may |
|---|---|---|---|
| `0x0000_0000` | 128 KB | Program RAM: code, data, stack | Fetch, read, write |
| `0x1000_0000` | 64 bytes | Registers ([6](#6-registers)) | Read, write |
| `0x2000_0000` | 128 KB | Cart buffer: the whole `.pf8` file | Read |

From outside, the console has a **loader port** (for the test bench now,
for the board's ARM processor in M5), the buttons, and the debug outputs.

## 3. The CPU

### 3.1 What a CPU core does

A CPU core repeats three steps for ever: **fetch** the next instruction
from memory (at the address in its program counter), **decode** it (which
operation, which registers), and **execute** it (add, load, jump...).
RISC-V instructions are 32 bits each; `add a0, a0, a1` adds two of the
core's 32 registers into a third.

Doing the steps one after another would take several clock cycles per
instruction. A **pipeline** overlaps them, like a production line: while
one instruction executes, the next is being decoded and the one after
fetched. Each step is a **stage**, with registers between stages, so each
stage has a whole clock cycle for its share of the work. A new instruction
can then finish every cycle, even though each one takes several cycles
from start to end.

Pipelines have one cost the rest of this guide comes back to: when an
instruction needs the result of one still in the pipeline, or memory is
slow to answer, the stages behind it have to wait (a **stall**).

### 3.2 CV32E40P

The console's CPU is [CV32E40P](https://github.com/openhwgroup/cv32e40p),
an open-source RISC-V core from the OpenHW Group, chosen in
[R3](research/r3-riscv-core.md). Its source is a submodule,
`third_party/cv32e40p`; we change nothing in it, and replace one of its
files with our own copy ([3.3](#33-the-fpu-and-its-pipeline)).

- **RV32IMF**: the base 32-bit instructions (I), integer multiply and
  divide (M), and single-precision floating point (F).
- **Four stages**: fetch, decode, execute, write-back. Its fetch stage has
  a small **prefetch buffer**: it asks memory for the next few
  instructions before they are needed, so fetching rarely makes the core
  wait. (This shows up in [9.2](#92-the-test-programs).)
- **Two memory ports**: one for instruction fetches, one for data loads
  and stores, each with its own handshake ([4](#4-the-bus)). Both can be
  busy in the same cycle.
- **Machine mode only**: no operating system, no memory protection. The
  game is the only program and can reach every address.

[`pf8_console.sv`](../hw/console/rtl/pf8_console.sv) creates it with
`FPU=1` and ties off what we do not use: interrupts, the debug module, the
clock-gating test input. Its clock gate is replaced by a plain wire
([10.4](#104-the-clock-gate-that-isnt)).

### 3.3 The FPU and its pipeline

Floating-point operations are done by a separate unit, the **FPU** (from
the [FPnew](https://github.com/openhwgroup/cvfpu) library), which the core
hands each float instruction to. Its multiply-add circuit is long: a
signal needs about 17 ns to pass through it on the KV260's chip, while a
100 MHz clock gives 10 ns.

The fix is to cut the circuit into pieces with registers between them, as
the core's pipeline does: three registers make four pieces, each short
enough for a cycle. The FPU library can put the registers in different
places. CV32E40P puts them all *after* the circuit, which does not shorten
it at all; we put them *through* it (`DISTRIBUTED`), which does. That is
the one line changed in our copy,
[`rtl/cv32e40p_fp_wrapper.sv`](../hw/console/rtl/cv32e40p_fp_wrapper.sv).
R7 measured it ([section 10](research/r7-console-cpu.md#10-the-core-on-the-fpga-m3-i7)):
about 53 MHz before, 100 MHz after.

The cost: each float instruction takes 3 more cycles to produce its result.
For the game that is about 8% more CPU cycles, still well under 1% of a
frame.

## 4. The bus

### 4.1 Two ports, one handshake

Each of the core's ports uses the same handshake, **OBI** (Open Bus
Interface):

1. The core raises `req` and puts the address on `addr` (and, for a
   store, `we`, the data and which bytes to write, `be`).
2. Whatever answers raises `gnt` ("granted") when it can take the request.
   The request is **accepted** at a clock edge where `req` and `gnt` are
   both high.
3. One cycle after accepting, the answer raises `rvalid`, with the data on
   `rdata` for a read. A store gets an `rvalid` too: it tells the core the
   store is done.

![Timing diagram: a read is accepted at the end of cycle 2 and its word comes back with rvalid in cycle 3. A store to GPU_CMD raises req in cycle 5, gnt stays low through cycles 5 and 6 because the FIFO is full, the store is accepted at the end of cycle 7 and rvalid follows in cycle 8](img/console-obi.svg)

`gnt` is how anything on the bus makes the core wait. While `gnt` is low,
the core keeps `req` and the address as they are and does nothing else:
the whole pipeline stalls. Nothing needs to remember the request; it
simply stays there until it is taken. R7 tested this with stores held for
up to 50 cycles
([section 5](research/r7-console-cpu.md#5-stores-the-bus-holds-back-m3-i2)).
P2 uses it for the GPU's FIFO.

### 4.2 Deciding where a request goes

[`pf8_bus.sv`](../hw/console/rtl/pf8_bus.sv) looks at the top bits of each
address to choose a block:

| Port | Address | Goes to |
|---|---|---|
| Instruction | `0x0000_0000`–`0x0001_FFFF` | Program RAM, port A |
| Data | `0x0000_0000`–`0x0001_FFFF` | Program RAM, port B |
| Data | `0x1000_0000`–`0x1000_003F` | Registers (`pf8_mmio`) |
| Data | `0x2000_0000`–`0x2001_FFFF`, reads only | Cart buffer |
| Either | anything else | Nobody: a bad access ([4.3](#43-bad-accesses)) |

Each test is a comparison of a few wires, done in the same cycle as the
request (combinational logic). The RAMs always grant at once; only the
registers may hold `gnt` low.

The answer comes a cycle later, so the bus remembers, in one small
register per port, which block it gave the last request to (`d_from`),
and passes that block's `rdata` back when `rvalid` comes. Since every block
here answers exactly one cycle after accepting, that is all the bus
needs: no queue, no counting.

### 4.3 Bad accesses

A request to an address nothing answers still has to be accepted and
answered, or the core would wait for ever. The bus grants it, answers a
read with 0, drops a write, and raises `i_bad` or `d_bad` for that cycle.
The registers count them in `BAD_ACCESS`.

CV32E40P has no input for reporting a bus error, so a counter is the
simplest way to notice. The test bench fails any program that makes a bad
access it did not expect. A fetch from a bad address returns 0, which is
not a valid instruction, so the core then takes an exception
([8.1](#81-start-up-code)).

## 5. Memory

Program RAM and the cart buffer are two copies of
[`pf8_ram2p.sv`](../hw/console/rtl/pf8_ram2p.sv): 32 768 words of 32 bits
(128 KB), with **two ports**. Each port can read or write one word per
clock cycle, independently of the other, so the core can fetch an
instruction and load data in the same cycle.

- A **read** gives the word on the port's `rdata` from the next cycle: one
  cycle, which is the one-cycle answer OBI expects.
- A **write** has four byte-enable bits, `we`: only the bytes whose bit is
  set change. That is how `sb` (store byte) and `sh` (store halfword)
  work: the core sends the whole word with only one or two `we` bits set.
- During a write, `rdata` keeps its old value ("no change"). On the FPGA
  the RAM is built from **UltraRAM**, the chip's large memory blocks, and
  that is the only mode UltraRAM has
  ([R7, section 9](research/r7-console-cpu.md#9-program-ram-in-ultraram-m3-i6)).
  The simulation body behaves the same, so simulation cannot pass on
  something the FPGA would do differently.

Who uses which port:

| RAM | Port A | Port B |
|---|---|---|
| Program RAM | Instruction fetches | Data loads and stores; the loader while the core is in reset |
| Cart buffer | The loader | Data loads |

Vivado cannot build UltraRAM from plain SystemVerilog with two ports and
byte writes, so the FPGA build (P6) uses a second body of the same module
with Vivado's own memory macro. Verilator cannot read that macro, which
is why there are two.

## 6. Registers

The registers are 32-bit words at `0x1000_0000` and up, in
[`pf8_mmio.sv`](../hw/console/rtl/pf8_mmio.sv). The SDK names them in
[`sdk/console/pf8_console.h`](../sdk/console/pf8_console.h).

| Offset | Name | Access | What it does | Since |
|---|---|---|---|---|
| `0x00` | `GPU_CMD` | Write | A command word for the GPU; waits while its FIFO is full | P2 |
| `0x04` | `GPU_READ` | Read | A `VRAM_READ` word; waits until there is one | P2 |
| `0x08` | `GPU_STATUS` | Read | Bit 0 GPU idle, bit 1 FIFO full, bit 2 read-back empty | P2 |
| `0x0C` | `GPU_FLIPS` | Read | Frames the GPU has finished | P2 |
| `0x10` | `BUTTONS` | Read | Buttons at the last frame tick | P2 |
| `0x14` | `FRAME` | Read | Frame ticks since reset | P2 |
| `0x18` | `FRAME_WAIT` | Read | Waits for the next frame tick | P2 |
| `0x1C` | `SEED` | Read | Random seed, set by the loader | P1 |
| `0x20` | `CYCLES` | Read | Clock cycles since reset | P1 |
| `0x24` | `DEBUG_CHAR` | Write | One character of debug text | P1 |
| `0x28` | `EXIT` | Write | Ends a test program with this code | P1 |
| `0x2C` | `BAD_ACCESS` | Read | Bad accesses since reset | P1 |

A register is not memory: reading `CYCLES` twice gives two different
numbers, and writing `DEBUG_CHAR` prints a character rather than storing
it. That is why the SDK reaches them through `volatile` pointers, which
tell the compiler that every read and write must really happen, in order.

Rules, all enforced by `pf8_mmio`: registers are whole words (use 32-bit
loads and stores); reading a write-only register, writing a read-only
one, or using an unused offset is a bad access.

Inside, `pf8_mmio` is a `case` on the register number (the offset divided
by 4) that says whether the request is allowed (`ok`), what a read returns
(`value`) and whether it may go ahead now (`ready`), and an `always_ff`
block that updates the counters every cycle and records the answer for the
next cycle.

### 6.1 Registers that wait

Three registers use the bus's `gnt` ([4.1](#41-two-ports-one-handshake))
to make the core wait, so the SDK never has to check before it acts:

- **`GPU_CMD`** grants a store only while the GPU's command FIFO is not
  full. The store is then the FIFO's `push`, in the same cycle. The CPU can
  send words far faster than the GPU draws them; when the 512-word FIFO
  fills, the CPU simply stops until there is room (*from user*, at the M3
  check-in).
- **`GPU_READ`** grants a load only while the read-back FIFO has a word.
  The load is the FIFO's `pop`, and the word is the answer. The SDK sends a
  `VRAM_READ` and immediately reads, and each read waits for the GPU to
  get there.
- **`FRAME_WAIT`** grants a load only at a frame tick
  ([6.2](#62-frame-timing-and-buttons)).

In SystemVerilog it is one line, `io_gnt = !ok || ready`: a request that
is not allowed at all (a bad access) never waits, anything else waits
until it is `ready`.

`GPU_STATUS` lets a program look without waiting: bit 0 is high when the
GPU has finished every command it was given (`idle`), bit 1 when the
command FIFO is full, bit 2 when the read-back FIFO is empty.

### 6.2 Frame timing and buttons

The game runs one frame per **frame tick**. The SDK's frame loop (P3) is
"wait in `FRAME_WAIT`, run one frame, repeat". There are two kinds of
tick, chosen by the console's `frame_fast` input:

- **Timed** (the FPGA): a counter, `timer`, counts clock cycles and ticks
  every `frame_period` cycles: 1 666 667 at 100 MHz is 60 per second. In M4
  the tick will come from the video output instead.
- **Fast** (simulation): a tick as soon as the core is waiting in
  `FRAME_WAIT` and the GPU is idle. The game cannot tell the difference: it
  waits either way, and its frame starts with the GPU finished. But the
  simulation skips the idle time, which is most of a real frame: about
  150 000 cycles a frame instead of 1 666 667
  ([R7, section 8](research/r7-console-cpu.md#8-simulation-speed-m3-i4)).

At each tick `FRAME` goes up by one, and the 16 button wires from outside
are copied into `BUTTONS`. Copying them at the tick, rather than reading
the wires whenever the game asks, means the buttons stay the same for a
whole frame, as they do on the desktop.

The test bench drives the button wires from an input log: while `FRAME`
is `n` it puts the log's byte `n` on them, so the tick that starts frame
`n` latches byte `n`, and frame `n` of the game sees the buttons the
desktop's frame `n` saw.

Fast mode trusts the GPU's `idle` flag to mean finished. That holds only
if `idle`, once high, never drops again without a new command word: the
test bench checks that on every cycle of every test
([9.1](#91-the-test-bench)).

## 7. Reset and loading

Reset puts every register in the design into a known state. The console
has two kinds:

- `rst_n` resets the whole console. (The `_n` means it is active when low:
  0 means "in reset".)
- `run` holds just the core in reset while the loader works. The core's
  reset is `rst_n && run`.

**Reset must fall.** Most of CV32E40P's flip-flops reset on the *falling
edge* of their reset signal, not on a clock edge. A reset that is low from
the very start never falls, so those flip-flops never reset; in R7 that
left the FPU's divider stuck
([R7, section 4](research/r7-console-cpu.md#4-divide-and-square-root-m3-i1)).
So the test bench starts with `rst_n` and `run` high, drops `rst_n`, drops
`run`, then raises `rst_n` again. On the FPGA, flip-flops also start at
known values when the chip is configured, so this is only a simulation
trap, but the bench gets it right.

**Loading.** While `run` is low, the loader owns program RAM's port B and
the cart buffer's port A. It checks the cart ([7.2](#72-what-the-loader-checks)),
writes every word of program RAM (the cart's code, then zeros, so the
program's `.bss` starts at zero), copies the whole cart file into the cart
buffer, sets `seed` and the start address (the cart's entry point), and
raises `run`. The core starts fetching at the start address on the next
cycle.

The loader port has one address and one data input for both RAMs;
`load_cart` says which one a word goes to:

| Port | Meaning |
|---|---|
| `load_en` | Write `load_data` this cycle |
| `load_cart` | 0: into program RAM; 1: into the cart buffer |
| `load_addr` | Word address, 15 bits (32 768 words, 128 KB) |
| `load_data` | The word |
| `seed`, `boot_addr` | Read when `run` rises |

### 7.1 The .pf8 cart

A game travels as one file, its **cart**: the compiled program and its
sprites, map and flags, in the `.pf8` format
([milestone3.md, 4.7](planning/milestone3.md#47-the-cart-format)). It
starts with a 32-byte header, then a table saying where each part, or
**section**, is in the file:

```
header, 32 bytes
  0   magic        "PF8\0"
  4   version      u16    1
  6   flags        u16    0
  8   entry        u32    the core's start address
  12  section_cnt  u32
  16  crc32        u32    checksum of every byte after the header
  20  total_size   u32    the whole file
  24  reserved     8 bytes of zero
section table: section_cnt entries of 16 bytes
  type u32, load_addr u32, size u32, offset u32
section data, each section starting on a 4-byte boundary
```

All numbers are little-endian, the CPU's own order, so the core can read
them as words straight from the cart buffer. Each section starts on a
4-byte boundary for the same reason.

| Section | Type | What | Used by |
|---|---|---|---|
| `CODE` | 1 | The program, ready to run: `.text`, `.rodata`, `.data` | The loader, into program RAM at `load_addr` |
| `BSS` | 2 | No data, only a size: the zeroed area after the code | The loader's checks |
| `GFX` | 3 | Sprite sheet, 8 KB | The SDK |
| `MAP` | 4 | Map cells | The SDK |
| `FLAGS` | 5 | Sprite flags, 256 bytes | The SDK |
| `EXTRA` | 9 | Other data (later) | The game |
| `META` | 15 | The title | People |

The road-crossing game's cart, as `pf8cart info` shows it:

```
hedgehog_console.pf8: 20324 bytes, entry 0x00000000, 6 sections
  CODE   load 0x00000000  size   9690  offset    128
  BSS    load 0x000025dc  size    384  offset      0
  META   load 0x00000000  size      8  offset   9820  "hedgehog"
  GFX    load 0x00000000  size   8192  offset   9828
  MAP    load 0x00000000  size   2048  offset  18020
  FLAGS  load 0x00000000  size    256  offset  20068
```

The **checksum** is CRC-32, the one zip files and PNG images use. It is a
32-bit number computed from every byte; change any byte, or any few bytes
together, and it comes out different. The loader computes it again and
compares, so a cart damaged on the way is refused instead of run.

### 7.2 What the loader checks

A cart comes from outside, so the loader trusts nothing in it. The checks
are in one small C library, [`sdk/src/pf8cart.c`](../sdk/src/pf8cart.c),
used by everything that reads carts: the test bench's loader, the cart
tool, the desktop runtime, the console's SDK, and in M5 the board's ARM
processor. It needs no C library itself, so the same file builds for the
PC and for RISC-V.

`pf8cart_check` decides whether the file is a good cart at all, and
refuses it with one of these messages:

| Refused because | Message |
|---|---|
| Under 32 bytes | `too short for a header` |
| Magic is not `PF8\0` | `not a .pf8 cart (bad magic)` |
| Version is not 1 | `unknown version` |
| `total_size` is not the file's size | `total size does not match the file` |
| Over 128 KB, the cart buffer's size | `bigger than the cart buffer (128 KB)` |
| Checksum wrong | `bad checksum` |
| Section table past the end | `section table runs past the end` |
| A section's data past the end | `a section runs past the end` |
| A section not on a 4-byte boundary | `a section does not start on a 4-byte boundary` |
| A `BSS` section with data | `a BSS section has data` |

`pf8cart_check_loadable` adds what the console needs to run it:

| Refused because | Message |
|---|---|
| No `CODE` section | `no code section` |
| Two `CODE` sections, or two `BSS` | `more than one code section`, `more than one BSS section` |
| `CODE` or `BSS` past the end of program RAM | `code does not fit in program RAM`, `BSS does not fit in program RAM` |
| `CODE` or `BSS` at an address not a multiple of 4 | `code or BSS not on a 4-byte boundary` |
| The entry point outside `CODE` | `the entry point is outside the code` |

The size checks are written so that a huge number cannot wrap round and
pass: `size > RAM_SIZE - load_addr`, never `load_addr + size > RAM_SIZE`,
which a `load_addr` near 4 GB would make small. Sections of types the
loader does not know are allowed and skipped, so a newer cart with extra
sections still runs.

A cart with no code is still a good cart: the desktop's cart is one.
`pf8cart_check` accepts it; only the console's loader refuses it.

### 7.3 Where the game finds its assets

The SDK asks its port for the assets with one more port function,
`pf8_port_assets()`, which returns where the sprite sheet, map and flags
are and how big they are. Both runtimes get them from a cart:

- **On the console**, the cart buffer holds the whole cart, so the assets
  are already in memory at `0x2000_0000`. The runtime checks the magic
  there and finds the sections; it does not copy them, and it does not
  compute the checksum again (the loader did, and the cart buffer is
  read-only, so nothing can have changed it).
- **On the desktop**, the runtime reads the cart file at start-up and runs
  the full `pf8cart_check`. The file is `--cart FILE`, or by default the
  program's own path with `.pf8` added: `game/hedgehog` reads
  `game/hedgehog.pf8`. The build puts the two side by side.

Either way the SDK then uploads the sprite sheet to the GPU and keeps the
map and flags, exactly as before. The game's code no longer contains its
assets, which is why the console's program shrank from 19 442 bytes in P3
to 9 690.

The desktop's cart has only the assets in it, no `CODE`: the desktop
program is a PC program, and building a RISC-V program just to throw its
code away would make the desktop build need the RISC-V compiler.

### 7.4 Making and reading carts

[`tools/pf8cart.c`](../tools/pf8cart.c) builds and inspects carts:

```
pf8cart build <out.pf8> [--elf game.elf] [--gfx f] [--map f] [--flags f]
                        [--title text] [--section type f]...
pf8cart info <cart.pf8> [--console]
```

`build --elf` reads the program the RISC-V linker made. An **ELF file** is
the linker's output format: besides the code it lists **segments**, each
saying "these bytes go at this address", and how many zero bytes follow
them. The tool turns the segments into one `CODE` section and the zeros
into `BSS`, and takes the entry point from the ELF. The asset files come
from `pf8asset assets`, which turns the sprite PNG and the map and flag
text files into raw `.gfx`, `.map` and `.flags` files.

`info` lists the sections, as in [7.1](#71-the-pf8-cart). With
`--console` it also runs the loader's checks and exits with an error if
the console would refuse the cart; the build runs it on every console
cart it makes.

`pf8_add_game` ([`cmake/Pf8Game.cmake`](../cmake/Pf8Game.cmake)) makes two
carts for each game: `<game>.pf8`, assets only, next to the desktop
program, and, with the RISC-V compiler, `<game>_console.pf8`, with the
code.

## 8. Programs for the console

### 8.1 Start-up code

When the core leaves reset it starts at address 0, where
[`sdk/console/crt0.S`](../sdk/console/crt0.S) is (the linker script makes
sure). It is a few lines of RISC-V assembly:

1. Set the stack pointer, `sp`, to the top of RAM. C needs a stack before
   any function can be called.
2. Point `mtvec` (where the core jumps on an exception) at `pf8_trap`.
3. Switch the FPU on, by setting `mstatus.FS`. Until then every float
   instruction is illegal.
4. Call `main`. If it returns, write its result to `EXIT`.

**Exceptions.** An illegal instruction, a jump to a misaligned address and
the like make the core jump to `mtvec`. `pf8_trap` writes
`0xE000_0000 + mcause` to `EXIT` (`mcause` says which exception), so a test
bench sees what went wrong. Without it the core would jump to address 0
and silently start again. CV32E40P only keeps bits 31 to 8 of `mtvec`, so
`pf8_trap` must start on a 256-byte boundary; the first version did not,
and an exception restarted the program in a loop until that was found.

### 8.2 The linker script

[`sdk/console/link.ld`](../sdk/console/link.ld) tells the linker where
everything goes: start-up code first at address 0, then code
(`.text`), constant data (`.rodata`), data (`.data`) and zeroed data
(`.bss`), all in the one 128 KB RAM; the stack at the top
(`_stack_top`), growing down. A program may move the stack top with a
`--defsym` (the RAM test does, [9.2](#92-the-test-programs)).

The build turns the linked ELF file into a flat `.bin` with `objcopy`: the
bytes exactly as they go into RAM from address 0. That is what the loader
writes.

### 8.3 No C library

The console uses no C library ([R7, section 6](research/r7-console-cpu.md#6-start-up-code-and-the-c-library-m3-i3)):
the game and SDK call none of its functions. The compiler itself may call
`memcpy` and `memset` (to copy a structure, for example), so
[`sdk/console/mem.c`](../sdk/console/mem.c) provides those and `memmove`
and `memcmp`. One trap: GCC recognises a loop that fills memory and
replaces it with a call to `memset`, which inside `memset` would call
itself for ever. An attribute on those functions turns that off.

`-lgcc` brings in GCC's own helpers, for the few operations the core has
no instruction for.

### 8.4 How CMake builds a program

[`cmake/RiscV.cmake`](../cmake/RiscV.cmake) finds the xPack GCC in
`.tools/` (which `scripts/setup.sh` downloads) and defines
`pf8_riscv_program(name SOURCES ...)`. It compiles and links the sources
with `crt0.S` and `mem.c`, using the same float flags as the desktop
(`-ffp-contract=off`), and makes `name.elf` and `name.bin`. If the compiler
is missing, the console's tests are skipped with a message and the rest of
the build carries on.

A game gets a console build for free: `pf8_add_game` (in
[`cmake/Pf8Game.cmake`](../cmake/Pf8Game.cmake)), which builds the desktop
program, also builds `<game>_console.elf` from the same game sources, the
SDK's `pf8.c`, `pf8g.c` and `pf8cart.c`, its font and the console runtime,
and packs it with the game's assets into `<game>_console.pf8`
([7.4](#74-making-and-reading-carts)). The road-crossing game's code is
9 690 bytes.

### 8.5 The SDK's runtime

The SDK talks to whatever it runs on through five *port* functions
([`sdk/src/pf8_port.h`](../sdk/src/pf8_port.h)): send a GPU word, read a
read-back word, read the buttons, print debug text, and find the assets. The desktop runtime
implements them with the C reference model and the keyboard; the console's,
[`sdk/console/runtime.c`](../sdk/console/runtime.c), with the registers:

| Port function | On the console |
|---|---|
| `pf8_port_gpu_write(w)` | Store `w` to `GPU_CMD` (waits while the FIFO is full) |
| `pf8_port_gpu_read()` | Load from `GPU_READ` (waits for the word) |
| `pf8_port_buttons(p)` | Player `p`'s byte of `BUTTONS`, six buttons as on the desktop |
| `pf8_port_print(s)` | Each character to `DEBUG_CHAR`, then a newline |
| `pf8_port_assets()` | The sections of the cart in the cart buffer ([7.3](#73-where-the-game-finds-its-assets)) |

Each is one or two instructions; the waiting happens in the hardware
([6.1](#61-registers-that-wait)). The rest of the SDK, and the game, are
the same C files the desktop compiles.

`main` is short:

```c
pf8__startup(PF8_SEED);   // reset the GPU, upload font and assets, pf8_init
for (;;) {
    (void)PF8_FRAME_WAIT; // wait for the tick; BUTTONS now holds this frame's buttons
    pf8__frame();         // input, pf8_update, pf8_draw, FLIP
}
```

The order matters: wait first, then run the frame, so frame `n` reads the
buttons latched at the tick that started it. The other way round, every
frame would see the previous frame's buttons; the game test catches that at
frame 40, the first frame of M1's log with a button pressed.

### 8.6 One frame, start to finish

![Timeline of one frame: at tick n the CPU runs pf8__frame for about 6 000 cycles, sending about 210 command words into the FIFO, then waits in FRAME_WAIT; the GPU takes the words as it gets to them and draws for most of the frame, then runs FLIP, which shows frame n, and goes idle; tick n+1 follows. About 150 000 cycles from tick to tick in fast mode; not to scale](img/console-frame.svg)

1. The tick: `FRAME_WAIT` grants the core's waiting load, and `BUTTONS`
   takes the frame's buttons.
2. `pf8__frame` reads the buttons, runs the game's `pf8_update` and
   `pf8_draw`, and ends with `FLIP`. Each drawing call (`pf8g_map`,
   `pf8g_spr`, `pf8g_print`...) becomes a few command words, stored to
   `GPU_CMD`. A frame of the road-crossing game is about 210 words, and its
   CPU work about 6 000 cycles.
3. The 512-word FIFO holds them all, so the CPU rarely waits for it; it
   goes straight to `FRAME_WAIT` and waits there.
4. Meanwhile the GPU works through the FIFO, drawing into VRAM, which takes
   most of the frame. `FLIP` copies the finished screen to the display
   buffer: frame `n` is shown.
5. The GPU is idle. In fast mode that is the next tick; in timed mode the
   tick comes when the 1/60 s is up.

So the console's frame is almost all GPU work, as R7 predicted: in the game
test, about 154 000 cycles from tick to tick, of which the CPU is busy for
about 4%.

## 9. Testing

### 9.1 The test bench

[`hw/console/tb/console_tb.cpp`](../hw/console/tb/console_tb.cpp) drives
the whole console, built by Verilator:

```
console_tb <cart.pf8 | program.bin> [-c cycles] [-s seed] [-b bad] [-x code]
           [-i input.log] [-n frames] [-f frames-out] [-w words-out] [-o out-prefix]
           [--timed period] [--cart-first] [-v] [--stats file.csv] [--budget cycles]
```

It resets the console the way [7](#7-reset-and-loading) describes, loads
the program through the loader port (a cart if the file starts with
`PF8\0`, checked first; otherwise a plain binary, for the small tests,
started at address 0), raises `run`, and clocks until the
program writes `EXIT` (or, with `-n`, until the GPU has shown that many
frames). Debug text goes to the terminal. The buttons come from an input
log (`-i`), whose seed also goes into `SEED` unless `-s` says otherwise.

**Checking the GPU as it goes.** Just before each clock edge, the bench
looks at what crosses between the CPU and the GPU at that edge: a word the
GPU takes from `GPU_CMD` is also given to the C reference model, and a word
the CPU takes from `GPU_READ` is checked against the model's. The checking
code is shared with M2's GPU bench, in
[`hw/gpu/tb/gpu_check.h`](../hw/gpu/tb/gpu_check.h). Then:

- each time the GPU shows a frame, its display buffer and palette are
  compared with the model's copy from the same `FLIP` (the CPU may already
  have sent the model the next frame's words, so the model keeps a copy at
  each `FLIP`);
- at each frame tick in fast mode the GPU is idle, so everything is
  compared, all 64 KB of VRAM included;
- at the end, once the GPU is idle, everything again.

A cart the loader's checks refuse is not run: the bench prints
`cart refused:` and the reason, and exits with code 3.

A run passes if all of those match, the exit code is the expected one
(`-x`, default 0), the number of bad accesses is too (`-b`, default 0), and
the GPU's idle flag never dropped without a new command word
([6.2](#62-frame-timing-and-buttons)). It fails at the cycle limit.

**Measuring.** For each frame, from one tick to the next, the bench counts
the cycles the CPU runs, the cycles it waits for the GPU's registers, and
the cycles the GPU is busy ([9.4](#94-what-a-frame-costs)). It prints the
averages and maxima at the end; `-v` prints every frame, and
`--stats file.csv` writes them all to a file. `--budget n` fails the run
if any frame takes more than `n` cycles from tick to tick.

The bench knows nothing about the CPU's insides: like the loader on the
board, it only uses the console's ports. (For measuring, the console has
two outputs only a bench needs: `cpu_wait_gpu`, high while the core waits
on `GPU_CMD` or `GPU_READ`, and `cpu_wait_frame`, high while it waits in
`FRAME_WAIT`.) Unlike R7's bench, which played
the part of memory itself, here the RAMs and bus are the real
SystemVerilog.

### 9.2 The test programs

In [`hw/console/tests/sw/`](../hw/console/tests/sw/), small C programs.
Each returns its number of failed checks, and prints what failed.

| Test | Checks |
|---|---|
| `console_ram` | Byte, halfword and word loads and stores at every alignment, including misaligned ones (the core splits those into two requests), at the bottom and top of RAM; signed loads; RAM starts at zero; and every address line (a marker in the last word must not show up at any address one bit away) |
| `console_fpu` | R7's 10 000 divisions and 10 000 square roots: the hash must be the PC's |
| `console_regs` | `SEED`, `CYCLES`, debug text, and eight deliberate bad accesses, each counted (`-b 8`) |
| `console_trap` | A jump outside program RAM: the fetches are bad accesses and return 0, an illegal instruction, so the program ends with `0xE000_0002` (`-x`). The core has already asked for 3 words there before the first one traps, because of its prefetch buffer (`-b 3`) |
| `console_gpu_flood` | 2 000 rectangles (8 000 words) as fast as the CPU can send them, in four frames. The FIFO fills (the program sees it full after most rectangles) and every word still arrives, in order |
| `console_gpu_read` | 4 096 bytes written to VRAM and read back, the longest one read; then reads of 1, 3 and 5 bytes at odd addresses. The CPU reads as soon as it asks, so `GPU_READ` waits |
| `console_frame_fast` | Fast mode: `FRAME_WAIT` returns each new frame number, `BUTTONS` holds the log's byte for it, the tick waits for a busy GPU, and comes quickly when it is idle |
| `console_frame_timed` | Timed mode with a 5 000-cycle period: exactly 5 000 cycles between ticks, and the same buttons |
| `console_cart` | A program reads its own cart from the cart buffer: the magic as bytes, a halfword and a word; `pf8cart_check_loadable` run on the core itself; the entry point is `_start`; the `META` and `EXTRA` sections found and compared, byte for byte. The `EXTRA` section is 7 000 numbered lines (77 000 bytes), so the cart is over 64 KB and its end needs the cart buffer's top address bit. Last, a write to the cart buffer: counted as a bad access (`-b 1`), and the word is unchanged |
| `console_cart_first` | The same, with the bench loading the cart buffer before program RAM |
| `console_cart_refused` | The same cart with one byte of its code changed: the bench must refuse it (`bad checksum`, exit code 3) without running it |
| `console_game` | The road-crossing game, from its cart, with M1's input log for 120 frames. Every frame is checked against the reference model, and afterwards all 120 against the frame hashes M1 stored, so the console plays exactly as the desktop did. Every frame must also fit in 1 666 667 cycles, a sixtieth of a second at 100 MHz |
| `console_game_full` | The same for all 948 frames of M1's log: about 140 million cycles, six and a half minutes. Labelled `long`: run it with `ctest --preset debug-long` |

`console_frame_fast` and `console_frame_timed` run the same program; the
seed tells it which mode to expect (0 for fast, otherwise the period).
Their input log is
[`hw/console/tests/buttons.log`](../hw/console/tests/buttons.log), 64
frames of made-up buttons.

Not on the console, but part of P4: `cart_library` (in
[`tests/test_cart.c`](../tests/test_cart.c)) builds carts, reads them
back, and makes each of the refusals in [7.2](#72-what-the-loader-checks)
happen, checking the message; `cart_info_desktop_not_loadable` checks
that the desktop's cart is refused by `pf8cart info --console`.

Run them with `ctest --preset debug -L console`. Together they take about a
minute, most of it `console_game` (18.6 million cycles); the console
simulates about 350 000 to 550 000 cycles a second (less with the GPU
busy).

`console_game` is run by [`hw/console/tests/game.cmake`](../hw/console/tests/game.cmake):
the bench writes every frame shown to a file, then `pf8frame check` (M1's
tool) compares them with the first 120 lines of
[`tests/replays/hedgehog.hashes`](../tests/replays/hedgehog.hashes). Two
deliberate mistakes were tried on it: the wrong seed fails at frame 0, and
reading the buttons a frame late ([8.5](#85-the-sdks-runtime)) at frame 40.

### 9.3 Breaking it on purpose

A test that passes proves little until it has been seen to fail. As in
M2, each of these bugs was put into the hardware by hand, one at a time,
and the tests were run:

| Bug | Caught by |
|---|---|
| A byte store writes the whole word | `console_ram` |
| The cart buffer accepts writes | `console_regs` |
| No `rvalid` after a store | all four (the core waits for ever) |
| Data reads answered from the instruction port | `console_ram`, `console_fpu`, `console_regs` |
| `SEED` can be written | `console_regs` |
| Bad fetches not counted | `console_trap` |
| The core runs while the loader is loading | all four |
| RAM's top address bit missing on the data port | `console_ram` |
| Address bit 9 missing on the data port | `console_ram` |
| `CYCLES` does not count | `console_regs` |

The two address-bit bugs got through at first: the RAM test wrote and read
back through the same wrong address, so it saw its own data. The
address-line check was added for them.

P2's registers, the same way:

| Bug | Caught by |
|---|---|
| `GPU_CMD` takes a word even when the FIFO is full | `console_gpu_flood` (words lost) |
| `GPU_READ` gives a word even when there is none | `console_gpu_read` |
| A fast tick does not wait for the GPU | `console_frame_fast` |
| `BUTTONS` reads the wires instead of the latched copy | both frame tests |
| `FRAME_WAIT` returns the old frame number | both frame tests |
| The timed period one cycle too long | `console_frame_timed` |
| `GPU_STATUS` bits 1 and 2 swapped | `console_gpu_read` |
| `GPU_READ` does not pop the word | `console_gpu_read` |
| The GPU's idle flag blinks high as it takes a word | every GPU test (the idle check) |

One change came out of this. The first version of fast mode waited for the
GPU to be idle two cycles in a row, in case its idle flag could blink high
for a cycle. Removing that guard broke no test, so instead of keeping a
guard nothing justified, the bench now checks the flag never blinks, and
the guard is gone. The last row shows that check catching a blink put in
on purpose.

P4's loading and cart buffer, the same way:

| Bug | Caught by |
|---|---|
| The cart buffer's top address bit missing | `console_cart`, `console_cart_first` |
| Program RAM's words also written into the cart buffer while loading | `console_cart_first` |
| The cart's words also written into program RAM while loading | `console_cart`, `console_game` |
| The cart buffer accepts writes | `console_cart` |

The first two got through at first. The test cart was under 64 KB, so
nothing used the top address bit; its `EXTRA` section was made 77 000
bytes long for it. And the bench loaded program RAM first, then the cart,
so program RAM's words that leaked into the cart buffer were written over
by the cart's own; `--cart-first` loads the other way round, and
`console_cart_first` runs the test that way. (One order alone cannot catch
both leaks: whichever RAM is loaded last hides a leak into it.)

### 9.4 What a frame costs

`console_game_full` writes every frame's numbers to
`build-debug/hw/console/tests/console_game_full.csv`, and
[`scripts/frame-chart.py`](../scripts/frame-chart.py) draws them
(*measured*):

![Line chart of cycles per frame over frames 0 to 946. GPU busy is about 179 000 cycles on the title screen (frames 0 to 39), drops to about 140 000 while playing (frames 40 to 850) and goes back up to about 178 000 for the game-over screen. CPU running stays near 6 000 throughout](img/console-cycles.svg)

| Per frame, frames 0 to 946 | Average | Max |
|---|---|---|
| Tick to tick (the whole frame) | 147 246 | 180 923 |
| GPU busy | 145 761 | 179 581 |
| CPU running | 5 972 | 7 337 |
| CPU waiting for the GPU's registers | 1 | 22 |

Before frame 0, start-up (loading the program, uploading the sprite sheet,
map and font to the GPU, `pf8_init`) takes 175 609 cycles. The 948th frame
is shown but not measured: the run stops at its `FLIP`, before the next
tick.

What the numbers say:

- **The GPU does nearly all the work.** The CPU runs for about 4% of each
  frame; the rest of the time it waits in `FRAME_WAIT` for the GPU to
  finish drawing. The title and game-over screens cost the GPU about
  35 000 cycles more than play: their text panels cover a large part of
  the screen.
- **The CPU almost never waits for the GPU.** In the whole game it spends
  1 012 cycles waiting on `GPU_CMD` or `GPU_READ`, in 46 frames. A frame
  sends about 184 command words on average, and the command FIFO holds
  512, so sending should never wait; the waits are most likely the reads
  (the game reads back 92 words in all, which would be two in each of
  those 46 frames). *From Claude*: the bench does not count the two kinds
  of wait separately.
- **Tick to tick is the GPU's time plus about 1 500 cycles.** At each tick
  the game runs `pf8_update` before `pf8_draw` sends its first command
  word, and the GPU has nothing to do until then.
- **The GPU's numbers are M2's.** The busiest frame keeps the GPU busy for
  179 581 cycles, exactly what M2 measured when its bench fed the GPU the
  recorded words ([GPU guide, 6.15](gpu-hardware.md#615-where-the-cycles-go)), and the averages agree
  within 2 cycles. A real CPU sending the words changes nothing for the
  GPU.
- **The CPU matches R7.** R7 measured 5 931 cycles a frame on average for
  the first 120 frames with the same three-stage FPU; with the real bus,
  registers and GPU, `console_game` measures 5 951.
- **Lots of room.** At 100 MHz a frame at 60 frames a second has
  1 666 667 cycles; the busiest uses 180 923, 10.9%. Even at the 50 MHz
  fallback ([milestone3.md, M3-Q5](planning/milestone3.md#2-decisions-this-milestone-starts-from))
  it would be 21.7%. Both game tests run with `--budget 1666667`, so a
  frame that grew past a sixtieth of a second would fail them.

In all, the 947 measured frames take 139 442 249 cycles: 1.4 seconds of
the console's time at 100 MHz, for a game that plays for 15.8 seconds. The
simulation runs about 358 000 cycles a second, so the test takes six and
a half minutes; R7 had estimated nine to ten.

## 10. On the FPGA

Everything so far ran in simulation. P6 builds the same SystemVerilog for
the KV260's chip with Vivado, to answer the question R7 left open
([M3-I8](planning/milestone3.md#5-investigations)): with the core, its
RAMs, the bus, the registers and the GPU all together, does it still run
at 100 MHz? Nothing is loaded onto the board yet; that is M5.

### 10.1 The build

[`hw/console/fpga/build.sh`](../hw/console/fpga/build.sh) runs Vivado on
[`build.tcl`](../hw/console/fpga/build.tcl), the same four steps as the
GPU's build ([GPU guide, 8.1](gpu-hardware.md#81-what-vivado-does)):
synthesis, optimisation, placement, routing. It reads:

- CV32E40P's files from the list CMake makes for the simulation, with our
  FPU wrapper and our clock gate in it, so both read the same core;
- the console's own modules, the GPU's, and the GPU core Calyx made;
- [`pf8_ram2p_xpm.sv`](../hw/console/fpga/pf8_ram2p_xpm.sv) instead of
  `pf8_ram2p.sv`: the same RAM module, built from UltraRAM with Vivado's
  memory macro ([5](#5-memory)).

As with the GPU, the console is built *out of context*: alone, as a block
for a bigger design, with its ports as loose wires rather than chip pins.
In M5 that bigger design adds the ARM side, the loader and the video
output. One more constraint says where the clock comes from (see
[10.3](#103-how-fast-it-can-run)). A build takes about 10 minutes.

```sh
cmake --build --preset debug     # makes the GPU core and the core's file list
hw/console/fpga/build.sh         # reports in build-fpga/console/
```

```
PF8: worst setup slack 0.432 ns at 10 ns (100 MHz)
PF8: worst hold slack 0.022 ns
| CLB LUTs                   | 14305 | ... | 117120 | 12.21 |
| CLB Registers              |  5358 | ... | 234240 |  2.29 |
| Block RAM Tile             |    18 | ... |    144 | 12.50 |
| URAM                       |    16 | ... |     64 | 25.00 |
| DSPs                       |     7 | ... |   1248 |  0.56 |
```

### 10.2 How big it is

*Measured*, from `utilization_hier.txt`:

| Block | LUTs | Flip-flops | Other |
|---|---|---|---|
| CPU (CV32E40P with its FPU) | 11 017 | 4 252 | 7 DSP blocks (the multipliers) |
| GPU | 3 145 (960 of them FIFO memory) | 883 | 18 block RAMs (VRAM, display buffer) |
| Bus | 71 | 5 | |
| Registers (`pf8_mmio`) | 46 | 218 | |
| Program RAM, cart buffer | | | 8 UltraRAM blocks each |
| **Whole console** | **14 305, 12.2% of the chip** | **5 358, 2.3%** | **16 of 64 UltraRAM, 18 of 144 block RAMs** |

The CPU is three-quarters of the logic, as R7 found building it alone
(11 175 LUTs then). The GPU is the size it was in M2 (3 141 LUTs then). The bus and the
registers, everything written for this milestone, are about 120 LUTs: an
address decoder, a few multiplexers, counters. Most of the registers'
flip-flops are the counters and latches of [6](#6-registers) (`CYCLES`,
the frame timer, `BAD_ACCESS`, `FRAME`, the buttons).

Each 128 KB RAM is 8 UltraRAM blocks of 32 KB, chained one after
another: Vivado *cascades* them, passing the address along from one
block to the next. More than half the chip is still free for M4's video
output and M6's sound.

One more global clock buffer shows in the report (`BUFGCE: 1`) than the
design asks for. The core's reset, `rst_n && run`, goes to 4 015
flip-flops, so placement moved it onto one of the chip's global networks,
which are made to reach many flip-flops at once (`vivado.log`: "inserted
BUFG to drive 4015 loads").

### 10.3 How fast it can run

The final build has 0.432 ns to spare out of 10, so its slowest path
takes about 9.6 ns: the console could run at about 104 MHz. That path is
inside the FPU, between two of the pipeline stages R7 added
([3.3](#33-the-fpu-and-its-pipeline)), in the unit that converts between
integers and floats.

It took three tries to get there (*measured*, each a full build):

| Build | Worst slack | About | Slowest path |
|---|---|---|---|
| 1. As first written | −0.539 ns | 95 MHz | Core → program RAM's address |
| 2. With `HD.CLK_SRC` | +0.211 ns | 102 MHz | Core → program RAM's address |
| 2b. Same, with Vivado's Explore directives | +0.097 ns | 101 MHz | Inside the FPU's multiply-add |
| 3. Also with no clock gate (final) | **+0.432 ns** | **104 MHz** | Inside the FPU's convert unit |

**Build 1 missed.** Its slowest path started at one of the core's debug
trigger registers, went through 22 levels of the core's fetch logic (does
this address match a trigger? is a jump being taken? which address
next?), then into program RAM's address input and along the cascade of 8
UltraRAM blocks, 0.2 ns per block. That much logic was already in R7's
core-alone build, but there the path ended at a port. Here it ends inside
a RAM.

But the report showed something else: the core's clock arrived 2.05 ns
after the clock edge, and the RAM's 0.09 ns after. That difference is
*clock skew*, and on this path it is time lost. The core's clock went
through its clock gate, which on the FPGA was a global clock buffer
(`BUFGCE`) with a real delay. The RAM's clock came straight from the
`clk` port, and out of context Vivado assumes a port's clock arrives at
once.

**Build 2: the clock as the board will have it.** On the board, `clk` will
come from the ARM side through a global clock buffer of its own, like
every clock on this chip. The property `HD.CLK_SRC` tells an out-of-context
build that a buffer drives the port, so it times the clock as the chip
will. With that, the same design met 100 MHz with 0.211 ns to spare. The
skew left on the worst path, 1.1 ns, was real: the core's clock went
through two buffers, the RAM's through one.

**Build 2b: working harder didn't help.** Vivado's Explore directives make
placement and routing try harder on timing. They sped up the RAM path, but
the FPU's multiply-add then came out worse, at 0.097 ns. The build keeps
the default directives.

**Build 3: no clock gate.** Taking the core's clock gate away removes the
second buffer, the skew with it, and 0.22 ns more is spare. The next
section says why that is safe.

**Hold slack.** Setup slack asks whether a signal arrives *in time* for
the next edge; hold slack asks whether it changes *too soon* after the
current one, before the receiving flip-flop has safely taken the old
value. Both must be positive. 0.022 ns is small but positive, and hold
does not depend on the clock speed, so slowing the clock would not help
or hurt it.

**Is 0.43 ns enough?** For now, yes. In M5 the console joins a larger
design and placement will change; the FPU's multiply-add path had
0.159 ns to spare in R7's build of the core alone, and was 0.153 ns short
in this milestone's first build. If 100 MHz is ever missed there, the decided
fallback is still one 50 MHz clock
([M3-Q5](planning/milestone3.md#2-decisions-this-milestone-starts-from)),
which the game could easily afford ([9.4](#94-what-a-frame-costs)).

### 10.4 The clock gate that isn't

CV32E40P asks for a *clock gate* in two places: a switch on the clock that
stops it, so the logic behind it stops switching and uses no power. The
sleep unit stops the core's clock while it sleeps (after a `wfi`
instruction, or before fetching starts), and `cv32e40p_top` stops the
FPU's clock while it has nothing to do. The core comes with a simulation
model of the gate and leaves the real one to whoever builds the core.

The console needs neither. It never sleeps: fetching is always on, and
the game never runs `wfi`. And the FPU library works on a free-running
clock in other cores. A gate only saves power, which this console does
not need to save. So [`cv32e40p_clock_gate.sv`](../hw/console/rtl/cv32e40p_clock_gate.sv)
is a wire: `assign clk_o = clk_i`. CMake puts it in the core's file list
in place of the simulation model, and the FPGA build reads the same list.

Before making that change, every console test ran with the wire in
simulation, the full 948-frame game included. Everything passed, and the
game took exactly the same number of cycles, all 139 798 064 of them.
Simulation and the FPGA now also use the same clock gate, where before
they differed: a latch model in simulation, a `BUFGCE` on the FPGA.

## Appendix A. Glossary

- **Accepted** (OBI): a request at a clock edge where `req` and `gnt` are
  both high.
- **Bad access**: a request to an address nothing answers, or a register
  used the wrong way. Counted in `BAD_ACCESS`.
- **Cart**: a game in one file, in the `.pf8` format: code, assets,
  title.
- **Cart buffer**: the 128 KB RAM the loader copies the cart into; the CPU
  reads it at `0x2000_0000`.
- **Cascade** (UltraRAM): blocks chained so they act as one bigger
  memory; the address passes from one block to the next.
- **Checksum**, **CRC-32**: a number computed from a file's bytes, to
  notice if any have changed.
- **Clock buffer** (`BUFG`, `BUFGCE`): a driver that puts a clock, or a
  signal with many loads, onto one of the chip's global networks. A
  `BUFGCE` can also stop the clock.
- **Clock gate**: a switch that stops a clock to save power.
- **Clock skew**: the difference between when the clock edge reaches two
  flip-flops; on a path from an early clock to a late one, time lost.
- **ELF**: the format of the linker's output: code plus a list of where
  each part goes in memory.
- **Exception**: the core's reaction to an instruction it cannot carry
  out; it jumps to `mtvec`, with the reason in `mcause`.
- **FPU**: floating-point unit.
- **Loader**: whatever puts the game into RAM and starts the core: the
  test bench now, the board's ARM processor in M5.
- **Memory map**: which addresses lead to which block.
- **OBI**: Open Bus Interface, the request/grant/valid handshake of the
  core's two ports.
- **Out of context**: built alone, as a block for a larger design, its
  ports loose wires rather than chip pins.
- **Pipeline**, **stage**: a circuit cut into steps by registers, so a new
  item can start every cycle.
- **Prefetch buffer**: the part of the fetch stage that asks for the next
  instructions before they are needed.
- **Section** (cart): one part of a cart (code, sprites, map...), found
  through the section table.
- **Slack**: how much time a path has to spare in one clock period;
  negative means it is too slow. *Setup* slack: does the signal arrive in
  time; *hold* slack: does it stay put long enough after the edge.
- **Stall**: a pipeline waiting, for example for `gnt`.
- **UltraRAM**: the KV260 chip's large memory blocks, 64 of them, used for
  program RAM and the cart buffer.

## Appendix B. Files

| File | What it is |
|---|---|
| `hw/console/rtl/pf8_console.sv` | The top module |
| `hw/console/rtl/pf8_bus.sv` | The bus |
| `hw/console/rtl/pf8_mmio.sv` | The registers |
| `hw/console/rtl/pf8_ram2p.sv` | The two-port RAM (simulation body) |
| `hw/console/fpga/pf8_ram2p_xpm.sv` | The two-port RAM, FPGA body: UltraRAM through Vivado's memory macro |
| `hw/console/rtl/cv32e40p_clock_gate.sv` | The core's clock gate: a wire, for simulation and the FPGA |
| `hw/console/fpga/build.sh`, `build.tcl` | The FPGA build check |
| `hw/console/rtl/cv32e40p_fp_wrapper.sv` | Our copy of CV32E40P's FPU wrapper, one line changed |
| `hw/console/tb/console_tb.cpp` | The test bench |
| `hw/gpu/tb/gpu_check.h` | Checking the GPU against the reference model; shared with M2's bench |
| `hw/console/tests/buttons.log` | Made-up buttons for the frame tests |
| `hw/console/tests/sw/*.c` | Test programs |
| `hw/console/CMakeLists.txt` | Builds the bench from CV32E40P's file list and ours |
| `sdk/console/crt0.S`, `link.ld`, `mem.c`, `pf8_console.h` | The RISC-V side of the SDK |
| `sdk/console/runtime.c` | The SDK's port functions on the registers, and `main` |
| `cmake/Pf8Game.cmake` | Builds each game for the desktop and, with the RISC-V compiler, for the console |
| `hw/console/tests/game.cmake` | Runs the game test and checks the frames against M1's hashes |
| `cmake/RiscV.cmake` | Finds the RISC-V compiler; builds programs |
| `scripts/frame-chart.py` | Draws the chart in [9.4](#94-what-a-frame-costs) from the bench's `--stats` file |
| `sdk/include/pf8cart.h`, `sdk/src/pf8cart.c` | The cart format and its checks, shared by every reader |
| `tools/pf8cart.c` | The cart tool: `build` and `info` |
| `tools/pf8asset.c` | Turns the sprite PNG, map and flags into raw files for carts |
| `tests/test_cart.c` | Tests of the cart library |
| `hw/console/tests/cart_refused.cmake` | Spoils a cart and checks the bench refuses it |
