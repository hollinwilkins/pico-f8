# R7: The console CPU in simulation

Status: research complete. Feeds milestone M3 (the console in
simulation), which is designed from these results. Its one question,
M3-Q5, is answered ([12](#12-open-questions)).

**Provenance and status labels used in this document**

- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude during research; not decided until the
  user agrees.
- *Measured*: seen in an experiment in this document.
- *Estimated*: worked out from measured numbers, not run end to end.
- *Tentative*: a leaning, not yet agreed. *Open*: not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. Tools and how the experiments run](#3-tools-and-how-the-experiments-run)
- [4. Divide and square root (M3-I1)](#4-divide-and-square-root-m3-i1)
- [5. Stores the bus holds back (M3-I2)](#5-stores-the-bus-holds-back-m3-i2)
- [6. Start-up code and the C library (M3-I3)](#6-start-up-code-and-the-c-library-m3-i3)
- [7. The game on the core (M3-I5)](#7-the-game-on-the-core-m3-i5)
- [8. Simulation speed (M3-I4)](#8-simulation-speed-m3-i4)
- [9. Program RAM in UltraRAM (M3-I6)](#9-program-ram-in-ultraram-m3-i6)
- [10. The core on the FPGA (M3-I7)](#10-the-core-on-the-fpga-m3-i7)
- [11. What this means for M3](#11-what-this-means-for-m3)
- [12. Open questions](#12-open-questions)
- [13. Not yet answered](#13-not-yet-answered)
- [Appendix A. Experiment details](#appendix-a-experiment-details)

## 1. Question and short answer

**Question:** before designing M3, does the CV32E40P core run our game, and
what does it need around it? The investigations come from
[milestone 3](../planning/milestone3.md#5-investigations-carried-in), plus
one carried from R3:

- **M3-I1:** why do divide and square root hang in Verilator
  ([R3-I1](r3-riscv-core.md#8-not-yet-answered))?
- **M3-I2:** when the bus holds back a store (as a full GPU FIFO will),
  does the core simply wait?
- **M3-I3:** what start-up code, linker script and C library does a
  bare-metal game need?
- **M3-I4:** how fast do the core and the GPU simulate together?
- **M3-I5:** how much program RAM does the game need, stack included
  ([R3-I3](r3-riscv-core.md#8-not-yet-answered))?
- **M3-I6:** can program RAM and the cart buffer live in UltraRAM, and
  answer in one cycle at 100 MHz?
- **M3-I7:** how big and how fast is CV32E40P with its FPU on the KV260's
  FPGA ([R3-I2](r3-riscv-core.md#8-not-yet-answered))?

**Short answer** (*measured* unless marked):

- **Divide and square root work.** The hang was a bug in R3's test bench,
  not in the core: the bench never gave the reset a falling edge, so part of
  the FPU never reset. Hardware `fdiv.s` and `fsqrt.s` now match the PC bit
  for bit over 20 000 random inputs, and are 12 times faster than software
  ([4](#4-divide-and-square-root-m3-i1)).
- **A held-back store simply waits.** Every word arrives once and in order,
  and each held cycle costs exactly one cycle
  ([5](#5-stores-the-bus-holds-back-m3-i2)).
- **The game needs no C library.** It calls none of its functions; 17
  lines of start-up assembly and a 10-line linker script are enough
  ([6](#6-start-up-code-and-the-c-library-m3-i3)).
- **The game runs on the core and draws exactly what the desktop build
  draws:** its first 120 frames of GPU words are identical, byte for byte.
  It needs 19 KB of program RAM and 256 bytes of stack, leaving 109 KB of
  the 128 KB free. After the first frame it uses about 5 500 CPU cycles a
  frame, under 1% of a 60 fps frame ([7](#7-the-game-on-the-core-m3-i5)).
- **Core plus GPU simulate at about 1.7 frames a second** (*estimated*),
  if the simulation skips the idle wait for the next frame: 120 frames in
  about 70 seconds ([8](#8-simulation-speed-m3-i4)).
- **UltraRAM works**, through Vivado's `xpm_memory_tdpram` macro: 8
  UltraRAM blocks, one cycle, with plenty of time to spare at 100 MHz.
  Vivado will not infer it from plain SystemVerilog
  ([9](#9-program-ram-in-ultraram-m3-i6)).
- **The core with its FPU reaches 100 MHz, but only just.** As shipped it
  reaches about 53 MHz, because the FPU's pipeline registers all sit after
  its multiply-add. Spreading three registers through the FPU instead (a
  one-line change, in our own copy of one file) meets 100 MHz with 0.16 ns
  to spare. Float instructions then take 3 more cycles; the game's frames
  take about 8% more CPU cycles, still under 1% of a frame. The core uses
  about 10% of the chip's logic ([10](#10-the-core-on-the-fpga-m3-i7)).
  *From user* ([M3-Q5](#12-open-questions)): use this, so the whole console
  runs on one 100 MHz clock.

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| The CPU is CV32E40P with its FPU (RV32IMF) | From user ([R3](r3-riscv-core.md#9-open-questions)) | Decided |
| GCC from the pinned xPack download | From user ([R3](r3-riscv-core.md#9-open-questions)) | Decided |
| A store to a full GPU FIFO waits in hardware | From user ([M3-Q3](../planning/milestone3.md#2-decisions-this-milestone-starts-from)) | Decided |
| Program RAM and cart buffer: 128 KB each, in UltraRAM if it works | From user ([M3 check-in](../planning/milestone3.md#2-decisions-this-milestone-starts-from)) | Decided |
| Research before design, written up as R7 | From user (M3-Q4) | Decided |

## 3. Tools and how the experiments run

| Tool | Version |
|---|---|
| CV32E40P | submodule `third_party/cv32e40p` at `b353438` |
| Verilator | 5.032 |
| RISC-V GCC | xPack `riscv-none-elf-gcc` 15.2.0 |
| Vivado | 2026.2 (experiments 5 and 6 only) |

R7 does not change the CV32E40P source. Experiment 6 uses a copy of one
of its files, kept in the experiment's folder ([10](#10-the-core-on-the-fpga-m3-i7)).

The CV32E40P source is now a submodule of the repo, as Calyx is. The core
is turned into a C++ model with Verilator, with `FPU=1`. A C++ test bench,
[`tb.cpp`](../../hw/experiments/r7/tb.cpp), plays the part of the rest of
the console: it holds a 128 KB RAM, answers the core's two bus ports
(instructions and data), and provides a few registers at `0x1000_0000`
for the program to talk to it: an output word, an exit register, a
character register for debug text and a cycle counter.

The core's buses use **OBI**: the core raises `req` with an address, the
memory answers `gnt` ("granted") when it accepts the request, and for a
read, `rvalid` with the data one cycle later. Holding `gnt` low makes the
core wait; experiment 2 uses that.

For experiment 3 the bench is built a second time, as the *console bench*,
with M1's C reference model linked in to stand in for the GPU:

![The game, compiled for RV32IMF, is loaded into the bench's RAM. The core reaches registers at 0x1000_00xx: a GPU word register feeds the C reference model, a read-back register returns its answers, and a buttons register reads M1's input log. Every GPU word is saved and compared with the desktop build's game.trace](img/r7-console-bench.svg)

The experiments are in
[`hw/experiments/r7/`](../../hw/experiments/r7/). One script rebuilds and
runs them: `hw/experiments/r7/run.sh` (output in `build-r7/`). The Vivado
experiments run only when named (`run.sh exp5`, `run.sh exp6`).

## 4. Divide and square root (M3-I1)

R3 found that the first `fsqrt.s` or `fdiv.s` instruction stopped the core
for good. The cause was the test bench's reset, not the core (*measured*: changing
only the reset makes the hang go away):

- Many of the core's flip-flops reset on the **falling edge** of the reset
  signal (`always @(posedge clk or negedge rst_ni)`), not on a clock edge
  while reset is low.
- R3's bench held `rst_ni` low from time 0. A signal that starts low never
  *falls*, so those flip-flops never reset; they keep whatever value the
  simulator starts them with.
- Most of the core recovers anyway, because its flip-flops are also
  clocked during reset. The FPU's are not: its clock is **gated** (turned
  off) whenever it is idle, which it is throughout reset. The divide unit was never put into its
  idle state, so the first divide waited forever.

The fix is in the bench: start reset high, drop it, then raise it again.
Real hardware is not affected by this; on the FPGA the flip-flops start
at known values, and the M3 console will reset the same way the fixed
bench does.

![Before: rst_ni low from time 0, so no falling edge; the FPU clock is gated off, so its divide/sqrt flip-flops are never reset and fdiv.s hangs. After: rst_ni starts high, falls (resetting every negedge flip-flop), then rises; fdiv.s and fsqrt.s finish](img/r7-reset-edge.svg)

With the fix (*measured*):

| Build | Result word | Cycles | Program size |
|---|---|---|---|
| Hardware `fdiv.s` / `fsqrt.s` | `43520209` | 3 348 | 164 bytes |
| Software (`-mno-fdiv`) | `43520209` | 39 368 | 3 980 bytes |

The same result as software and the PC, 12 times faster, and 3.8 KB
smaller. A wider test, 10 000 random divisions and 10 000 random square
roots (every exponent, both signs, some subnormals), hashed on the core
and on the PC, gives the same hash, `caf2cae2`. 5 006 results were NaN
(square roots of negative numbers, mostly) and are counted rather than
hashed, because RISC-V always returns one standard NaN (`0x7fc00000`)
while x86 returns another; the game never prints a NaN, so this does not
matter for matching frames.

So `-mno-fdiv` is no longer needed.

## 5. Stores the bus holds back (M3-I2)

*From user:* a store to a full GPU FIFO waits in hardware. In OBI terms,
the FIFO holds `gnt` low while it is full. Experiment 2 checks the core
handles that: a program sends 1 000 words and a checksum to the output
register, and the bench holds every store to a register waiting for 0, 1,
5 or 50 cycles before granting it.

*Measured:* at every hold time all 1 001 words arrived once, in order, and
matched the same computation in Python. Each held cycle added exactly one
cycle to the run. Nothing else is needed; the core simply waits.

## 6. Start-up code and the C library (M3-I3)

A bare-metal program needs three pieces the desktop gives for free
([`sw/`](../../hw/experiments/r7/sw/)):

- **Start-up code**, [`crt0.S`](../../hw/experiments/r7/sw/crt0.S): sets the
  stack pointer to the top of RAM, switches the FPU on (`mstatus.FS`; until
  then every float instruction is illegal), zeroes `.bss` (C's
  uninitialised globals), calls `main`, and writes the exit register if
  `main` returns.
- **A linker script**, [`link.ld`](../../hw/experiments/r7/sw/link.ld):
  everything in one 128 KB RAM at address 0, start-up code first, then
  code, read-only data, data and `.bss`; the stack grows down from the top.
  The loader copies the whole image into RAM, so data needs no copying at
  start-up.
- **A port** of the SDK's platform layer to the console's registers,
  [`exp3/console.c`](../../hw/experiments/r7/exp3/console.c): GPU words
  to `+0x10`, read-back from `+0x14`, buttons from `+0x18`. It replaces the
  desktop's window and keyboard code.

*Measured:* the game was built three ways, with full newlib, newlib nano,
and with no C library at all (`-nostdlib`, plus `memset` and `memcpy` in
[`exp3/mem.c`](../../hw/experiments/r7/exp3/mem.c), which GCC may call on
its own for struct copies). All three are the same size: text 19 000,
data 6, `.bss` 360 bytes. The linker removed every library function,
because the game and SDK call none. The SDK's own `pf8_sin` and friends
([R3, section 6](r3-riscv-core.md#6-matching-the-c-reference-model-bit-for-bit))
already keep it out of the maths library.

*From Claude, tentative:* the console build uses no C library, so nothing
of a library's start-up, `malloc` or `printf` comes along unasked. A game
that wants one later can add it.

## 7. The game on the core (M3-I5)

Experiment 3 runs the game, compiled for the core, on the console bench
([3](#3-tools-and-how-the-experiments-run)) for the first 120 frames of
M1's recorded play-through, with M1's input log providing the buttons.

*Measured:*

- **Same output.** Every GPU word the core sent is identical to the first
  120 frames of `game.trace`, which the desktop build records. The game,
  SDK, float maths and input handling all behave the same on the core.
- **Size.** Program 19 366 bytes (text, data and `.bss`). The bench fills
  RAM with a marker and then looks for the deepest word written: the stack
  reached 256 bytes. That leaves 111 448 bytes of the 128 KB free, so
  128 KB is ample for this game; even 32 KB would do, but the decided
  128 KB leaves room for bigger games.
- **CPU time.** Frame 0 takes 180 742 cycles (setting up, including
  uploading the sprites and map). Every later frame takes about 5 504
  cycles on average and 6 154 at most. At 100 MHz a 60 fps frame is
  1 666 667 cycles, so after the first frame the game needs under 0.4% of
  it (under 1% even at 50 MHz).

Nearly all the frame's work is the GPU's, not the CPU's
([M2](../planning/milestone2.md): about 146 000 GPU cycles a frame).

## 8. Simulation speed (M3-I4)

*Measured:* the core alone simulates at about 390 000 cycles a second,
and 320 000 with the reference model attached. The M2 GPU simulates at
about 1.12 million cycles a second. *Estimated:* the two together, one
cycle each per step, about 250 000 cycles a second.

What a frame costs to simulate depends on the frame timer:

- **Real timing.** A frame is 1 666 667 cycles at 100 MHz; almost all of
  them are the CPU waiting for the next frame. About 6.7 seconds per frame,
  so the whole 948-frame replay takes about 1¾ hours.
- **Skipping the wait** (*from Claude, tentative*). The simulated frame
  timer ticks as soon as the CPU and GPU are both idle, rather than after a
  fixed time. A frame is then about 150 000 cycles: about 1.7 frames a
  second, 120 frames in about 70 seconds and the whole replay in 9–10
  minutes.

So a 120-frame test can run on every build, and the whole replay with the
`long` label, as M2 did for the GPU.

## 9. Program RAM in UltraRAM (M3-I6)

The KV260's chip has 64 **UltraRAM** blocks of 32 KB (288 Kbit) each,
besides its block RAM. *From user:* program RAM and the cart buffer go
there, 128 KB each.

The core needs two ports into program RAM (instructions and data, both
in the same cycle) and byte writes (a `sb` store changes one byte of a
word). UltraRAM supports both, but with one rule: in a cycle that writes,
the port's read output stays as it was ("no change" mode).

*Measured* (experiment 5, Vivado 2026.2, 128 KB, out of context at
100 MHz):

| Version | Result |
|---|---|
| Plain SystemVerilog, one port, byte writes | UltraRAM |
| Plain SystemVerilog, two ports, whole-word writes | UltraRAM |
| Plain SystemVerilog, two ports, byte writes (Vivado's own template) | Refused ("invalid write mode"): falls back to 32 block RAMs |
| Vivado's `xpm_memory_tdpram` macro, two ports, byte writes | **8 UltraRAM**, 1 LUT, 7.35 ns slack, one-cycle read |

**8 blocks, not 4.** An UltraRAM block is 4 096 words of 72 bits. A
128 KB RAM of 32-bit words is 32 768 words deep, so it takes 8 blocks and
uses only 32 of each word's 72 bits. Program RAM and the cart buffer
together take 16 of the 64 blocks (25%), not 8 as the M3 plan assumed. That
still leaves 48 blocks free, so the decision stands; a cart buffer read 64
bits at a time would need only 4 blocks, if space ever matters.

The XPM macro is Vivado's own library, so it does not exist for Verilator.
*From Claude, tentative:* the RAM is one small SystemVerilog module with two
bodies: the XPM macro for the FPGA and a plain model for simulation,
chosen by a define. Only the plain model is tested in simulation, so it must
behave exactly as the macro: one-cycle read, "no change" on writes.

## 10. The core on the FPGA (M3-I7)

Experiment 6 builds CV32E40P with its FPU for the KV260, out of context
at 100 MHz, with the core's clock gate replaced by the FPGA's own
clock-gating buffer (`BUFGCE`). The FPU can be pipelined: `FPU_ADDMUL_LAT`
and `FPU_OTHERS_LAT` add register stages to its add/multiply unit and its
other units, at the cost of that many cycles per float instruction.

*Measured:*

| FPU stages (add/mul, other) | Slack at 10 ns | About | LUTs | Flip-flops | DSPs |
|---|---|---|---|---|---|
| 0, 0 (as in simulation) | −8.947 ns | 53 MHz | 11 604 (9.9%) | 3 659 | 7 |
| 1, 1 | −4.614 ns | 68 MHz | 11 481 | 3 784 | 7 |
| 2, 2 | −7.308 ns | 58 MHz | 11 498 | 3 914 | 7 |
| 2, 2, with retiming | −7.308 ns (unchanged) | 58 MHz | 11 498 | 3 914 | 7 |

With no stages, the slowest path runs from the core's decode stage through
the whole fused multiply-add (66 logic levels) and back. With one stage it
still crosses the whole multiply-add before the first register (61
levels), because the FPU library places its pipeline registers *after*
the unit (CV32E40P's FPU wrapper sets `PipeConfig` to `AFTER`). A second
stage there does not help either: the 2-stage path is the same 63-level
crossing. Vivado's retiming, which can move registers backwards through
logic, gave exactly the same result.

The FPU library offers other placements. `DISTRIBUTED` spreads the
stages through the unit: the first goes in the middle of the multiply-add,
the second at its input, the third at its output. Changing that one word
needs a copy of the wrapper, `cv32e40p_fp_wrapper.sv`, which is in
[`exp6/`](../../hw/experiments/r7/exp6/cv32e40p_fp_wrapper.sv); the
submodule is untouched. *Measured*:

| FPU stages, distributed | Slack at 10 ns | About | LUTs | Flip-flops | DSPs |
|---|---|---|---|---|---|
| 1, 1 | −0.779 ns | 93 MHz | 11 316 | 3 927 | 7 |
| 2, 2 | −0.485 ns | 95 MHz | 11 330 | 4 149 | 7 |
| **3, 3** | **+0.159 ns** | **100 MHz** (met) | 11 175 | 4 307 | 7 |

With three stages the slowest path is inside the multiply-add, between two
of its own stages (34 levels), and it fits.

**Does it still compute the same?** The decoder knows each instruction's
latency, so the core waits the extra cycles; nothing else changes. Run on
Verilator with distributed stages (*measured*):

| Stages | 20 000 divisions and square roots | First 120 frames | CPU cycles per frame (after frame 0) |
|---|---|---|---|
| 0 (as shipped) | hash `caf2cae2` | identical | average 5 504, max 6 154 |
| 2, distributed | hash `caf2cae2` | identical | average 5 790, max 6 570 |
| 3, distributed | hash `caf2cae2` | identical | average 5 931, max 6 809 |

At 100 MHz a frame is 1 666 667 cycles, so 6 809 is 0.4% of it.

**The margin is thin.** 0.16 ns is a core built alone. Joined to its RAMs,
the bus and the FIFO, placement changes and the margin may vanish. That is
[M3-I8](#13-not-yet-answered); the owner's fallback, if it does, is one
50 MHz clock ([12](#12-open-questions)).

The size is fine: about a tenth of the chip's logic, next to the GPU's
3%.

## 11. What this means for M3

*From Claude, tentative*, to be written into M3's design:

- **Reset falls.** The console's reset starts high, falls, then rises, in
  simulation and on the FPGA.
- **Hardware divide and square root**, no `-mno-fdiv`.
- **The FIFO holds `gnt` low when full**; nothing else is needed.
- **No C library**: the R7 start-up code, linker script and `mem.c`
  become part of the SDK's console build.
- **One RAM module, two bodies**: XPM UltraRAM on the FPGA, a plain model
  in simulation.
- **The simulated frame timer skips idle time**, so a 120-frame core-plus-GPU
  test runs on every build and the full replay is a `long` test.
- **One 100 MHz clock** for CPU, GPU and FIFO, with the FPU's three
  stages distributed ([12](#12-open-questions)). The SDK's console build
  and every simulation use the same FPU settings as the FPGA, so the
  cycle counts measured in simulation are the hardware's.

## 12. Open questions

None. Answered:

**M3-Q5: how should the CPU be clocked?** The GPU met 100 MHz in M2 with
room to spare (about 141 MHz). The CPU as shipped does not (53 MHz), but
needs very few cycles ([7](#7-the-game-on-the-core-m3-i5)). The options
were:

| Option | What it means | Cost |
|---|---|---|
| A. One 50 MHz clock for CPU, GPU and FIFO | One clock, no crossing between clocks | The GPU's worst frame (frame 0) uses 27% of a frame instead of 14% |
| B. CPU at 50 MHz, GPU at 100 MHz | The FIFO becomes a two-clock FIFO ([R6-I2](r6-gpu-building-blocks.md#9-not-yet-answered)) | One more building block; simulation models two clocks |
| C. A deeper FPU pipeline, everything at 100 MHz | Three distributed FPU stages ([10](#10-the-core-on-the-fpga-m3-i7)) | A copied wrapper file; 3 more cycles per float instruction; a thin timing margin |

*From user:* **C**, falling back to **A** if C cannot be made to work.

## 13. Not yet answered

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| M3-I8 | The CPU, its RAMs, bus and FIFO built together for the FPGA at 100 MHz | Experiments 5 and 6 built them apart, and the core's margin is 0.16 ns; if it fails, the fallback is one 50 MHz clock | M3's FPGA build phase |

## Appendix A. Experiment details

All commands are run from the repo root after `scripts/setup.sh`. There
is no experiment 4: M3-I4 ([8](#8-simulation-speed-m3-i4)) is worked
out from the speeds reported by experiment 3 and M2.

### A.1 Experiment 1: divide and square root

`run.sh exp1`. Builds the bench (`tb`), then
[`exp1/fdiv.c`](../../hw/experiments/r7/exp1/fdiv.c) twice, with
hardware divide and with `-mno-fdiv`, and runs both. Then
[`exp1/fdiv_many.c`](../../hw/experiments/r7/exp1/fdiv_many.c) on the core
and, compiled with `-DHOST`, on the PC; the two print the hash and the
NaN count.

To see the reset bug, make `tb.cpp` hold `rst_ni` low from the first step
and run `fdiv.bin`: the run ends at the cycle limit. `tb -t <vcd> <from>
<to>` writes a waveform of chosen cycles.

### A.2 Experiment 2: held stores

`run.sh exp2`. [`exp2/stall.c`](../../hw/experiments/r7/exp2/stall.c)
sends 1 000 words and a checksum. The bench's `-g <n>` option holds
every store to a register for `n` cycles before raising `gnt`. A Python
snippet in `run.sh` computes what the words must be.

### A.3 Experiment 3: the game on the core

`run.sh exp3`. Needs the debug build (`cmake --build --preset debug`) for
the generated assets, font and the reference model library. Builds the
console bench (`tbc`, the same `tb.cpp` with `-DCONSOLE`), compiles the
game three ways and prints their sizes, then runs the no-library build for
120 frames:

```
build-r7/tbc build-r7/game_nolibc.bin -i tests/replays/hedgehog.log \
    -n 120 -w build-r7/game120.trace -e <__bss_end>
```

`-i` is the input log, `-n` the frame count, `-w` where to save the GPU
words, `-e` the end of `.bss`, below which the stack scan stops. The bench
prints cycles per frame, stack used and simulation speed. `run.sh`
then compares the words with the start of the desktop build's trace.

### A.4 Experiment 5: UltraRAM

`run.sh exp5` (Vivado). [`exp5/uram.tcl`](../../hw/experiments/r7/exp5/uram.tcl)
synthesises and places one RAM out of context at 100 MHz.
[`uram_infer.sv`](../../hw/experiments/r7/exp5/uram_infer.sv) is Vivado's
two-port byte-write template (refused);
[`uram_xpm.sv`](../../hw/experiments/r7/exp5/uram_xpm.sv) uses the XPM
macro. The one-port and whole-word variants in the table of
[9](#9-program-ram-in-ultraram-m3-i6) were edits of `uram_infer.sv`, not
kept.

### A.5 Experiment 6: the core on the FPGA

`run.sh exp6` (Vivado, about 10 minutes per build).
[`exp6/core.tcl`](../../hw/experiments/r7/exp6/core.tcl) reads the core's
FPU file list, swaps the simulation clock gate for
[`exp6/fpga_clock_gate.sv`](../../hw/experiments/r7/exp6/fpga_clock_gate.sv)
(`BUFGCE`), sets the two FPU latencies, and optionally turns on Vivado's
retiming, which moves registers across logic to balance paths. Each build
writes its timing and use reports to `build-r7/core_lat<n>_<retime>/`.

The distributed builds use the same script with a file list in which
CV32E40P's `cv32e40p_fp_wrapper.sv` is replaced by
[`exp6/cv32e40p_fp_wrapper.sv`](../../hw/experiments/r7/exp6/cv32e40p_fp_wrapper.sv);
the only change is `PipeConfig: fpnew_pkg::DISTRIBUTED`. Their reports go
to `build-r7/core_dist<n>/`. `run.sh exp6sim` builds the console bench with
the same file and 2 and 3 stages, and reruns the divide test and the
120-frame game check on it (no Vivado needed).
