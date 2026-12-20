# The pico-f8 console hardware: a guide for newcomers

Status: covers milestone 3's P1 (the CPU, the bus, program RAM, reset and
loading, the start-up code) and P2 (the GPU, its registers, frame timing
and buttons) and P3 (the SDK's console runtime, and the game running on
the console). Carts (P4) and the FPGA build (P6) are added as they are
built. The design and its reasons are in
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
clock-gating test input.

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
the cart buffer's port A. It writes every word of program RAM (the program,
then zeros, so the program's `.bss` starts at zero), sets `seed` and the
start address, and raises `run`. The core starts fetching at the start
address on the next cycle. In P4 the loader also checks the cart and fills
the cart buffer.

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
program, also builds `<game>_console.bin` from the same game sources, the
SDK's `pf8.c` and `pf8g.c`, its font, the game's assets, and the console
runtime. The road-crossing game is 19 442 bytes.

### 8.5 The SDK's runtime

The SDK talks to whatever it runs on through four *port* functions
([`sdk/src/pf8_port.h`](../sdk/src/pf8_port.h)): send a GPU word, read a
read-back word, read the buttons, print debug text. The desktop runtime
implements them with the C reference model and the keyboard; the console's,
[`sdk/console/runtime.c`](../sdk/console/runtime.c), with the registers:

| Port function | On the console |
|---|---|
| `pf8_port_gpu_write(w)` | Store `w` to `GPU_CMD` (waits while the FIFO is full) |
| `pf8_port_gpu_read()` | Load from `GPU_READ` (waits for the word) |
| `pf8_port_buttons(p)` | Player `p`'s byte of `BUTTONS`, six buttons as on the desktop |
| `pf8_port_print(s)` | Each character to `DEBUG_CHAR`, then a newline |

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
console_tb <program.bin> [-c cycles] [-s seed] [-b bad] [-x code] [-i input.log]
           [-n frames] [-f frames-out] [-w words-out] [-o out-prefix] [--timed period]
```

It resets the console the way [7](#7-reset-and-loading) describes, loads
the program through the loader port, raises `run`, and clocks until the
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

A run passes if all of those match, the exit code is the expected one
(`-x`, default 0), the number of bad accesses is too (`-b`, default 0), and
the GPU's idle flag never dropped without a new command word
([6.2](#62-frame-timing-and-buttons)). It fails at the cycle limit.

The bench knows nothing about the CPU's insides: like the loader on the
board, it only uses the console's ports. Unlike R7's bench, which played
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
| `console_game` | The road-crossing game with M1's input log for 120 frames. Every frame is checked against the reference model, and afterwards all 120 against the frame hashes M1 stored, so the console plays exactly as the desktop did |

`console_frame_fast` and `console_frame_timed` run the same program; the
seed tells it which mode to expect (0 for fast, otherwise the period).
Their input log is
[`hw/console/tests/buttons.log`](../hw/console/tests/buttons.log), 64
frames of made-up buttons.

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

## Appendix A. Glossary

- **Accepted** (OBI): a request at a clock edge where `req` and `gnt` are
  both high.
- **Bad access**: a request to an address nothing answers, or a register
  used the wrong way. Counted in `BAD_ACCESS`.
- **Exception**: the core's reaction to an instruction it cannot carry
  out; it jumps to `mtvec`, with the reason in `mcause`.
- **FPU**: floating-point unit.
- **Loader**: whatever puts the game into RAM and starts the core: the
  test bench now, the board's ARM processor in M5.
- **Memory map**: which addresses lead to which block.
- **OBI**: Open Bus Interface, the request/grant/valid handshake of the
  core's two ports.
- **Pipeline**, **stage**: a circuit cut into steps by registers, so a new
  item can start every cycle.
- **Prefetch buffer**: the part of the fetch stage that asks for the next
  instructions before they are needed.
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
