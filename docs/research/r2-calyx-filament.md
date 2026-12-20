# R2: Calyx and Filament for the GPU

Status: research complete for what can be tested without Vivado. Feeds
milestone M2 (GPU in simulation).

**Provenance and status labels used in this document**

- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude during research; not decided until the
  user agrees.
- *Assumed*: we are proceeding on it but might change our minds.
  *Tentative*: a leaning, not yet agreed. *Open*: not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. Tools and versions](#3-tools-and-versions)
- [4. Calyx](#4-calyx)
  - [4.1 What Calyx is](#41-what-calyx-is)
  - [4.2 Writing Calyx from Python (calyx-py)](#42-writing-calyx-from-python-calyx-py)
  - [4.3 Memories become ports](#43-memories-become-ports)
  - [4.4 Measured cost of control](#44-measured-cost-of-control)
- [5. Floating-point units](#5-floating-point-units)
- [6. Filament](#6-filament)
  - [6.1 What Filament is](#61-what-filament-is)
  - [6.2 What we tried](#62-what-we-tried)
  - [6.3 Floating point in Filament](#63-floating-point-in-filament)
- [7. How the pieces fit together](#7-how-the-pieces-fit-together)
- [8. Simulation flow](#8-simulation-flow)
- [9. Not yet answered](#9-not-yet-answered)
- [10. Open questions](#10-open-questions)
- [Appendix A. Experiment details](#appendix-a-experiment-details)
  - [A.1 Fill kernel](#a1-fill-kernel)
  - [A.2 Float unit test](#a2-float-unit-test)
  - [A.3 Filament pipeline example](#a3-filament-pipeline-example)

## 1. Question and short answer

**Question:** can the pico-f8 GPU realistically be built in Calyx (written
with the calyx-py Python library), with Filament for any pipelined logic, and
what does that look like in practice?

**Short answer:** yes. Every piece needed for the GPU's first version was
built and simulated in Verilator:

- Calyx compiles to SystemVerilog that Verilator simulates without problems.
- GPU memory (VRAM) can stay outside the Calyx code as an ordinary block RAM;
  Calyx just drives its ports ([4.3](#43-memories-become-ports)).
- A `rectfill`-style loop runs at **2 clock cycles per pixel** when written
  with Calyx's fixed-latency ("static") groups. That is far more than fast
  enough for a 128×128 screen ([4.4](#44-measured-cost-of-control)).
- Calyx's float units (from Berkeley HardFloat) give results bit-identical to
  the host CPU's floats, 2 cycles per operation ([5](#5-floating-point-units)).
- Filament compiles fixed-latency pipelines straight to SystemVerilog and
  rejects pipelines whose timing doesn't line up at compile time
  ([6](#6-filament)). A Filament module plugs into Calyx as a fixed-latency
  primitive ([7](#7-how-the-pieces-fit-together)).

What can't be answered yet: achievable clock speed and FPGA resource usage.
Both need Vivado, which is not installed ([9](#9-not-yet-answered)).

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| The GPU is written in Calyx, generated with calyx-py | From user (confirmed 2026-12-19) | Decided |
| Filament is used for any logic that needs pipelining | From user (2026-12-19) | Decided |
| The GPU starts with Calyx's built-in float units; our own units replace them later behind the same interface | From user (2026-12-03) | Decided |
| SystemVerilog is used for buses, FIFOs, video timing and the top level | From the architecture draft (author unclear); confirmed by user as part of the "assumed" list on 2026-12-19 | Decided |

## 3. Tools and versions

| Tool | Version | Notes |
|---|---|---|
| Calyx compiler | 0.7.1, source checkout `~/src/calyx` at `e1bca4b` (2026-11-17) | Already installed on linux-dev |
| calyx-py | same checkout | Pure Python, no dependencies; works by putting `~/src/calyx/calyx-py` on `PYTHONPATH` (the machine has no `python3-venv`) |
| Filament | `cucapra/filament` at `3c17db5` (2026-07-23), built with `cargo build --release` in about 20 s | Needs an SMT solver at run time |
| z3 | 5.5.0 prebuilt | Required by Filament; cvc5 also works |
| HardFloat | release 1, from `jhauser.us` | Fetched by Calyx's `primitives/float/get_hardfloat.sh` |
| Verilator | 5.032 | Already installed |

Setup notes:

- `~/.calyx/primitives` is an **older copy** of the primitive library. It
  lacks `fpToInt` and `intToFp`. Pointing the compiler at the checkout with
  `-l ~/src/calyx` avoids this.
- HardFloat must be compiled with one of its "specialization" directories,
  which set NaN conventions. We used `source/RISCV`, which matches our CPU.

## 4. Calyx

### 4.1 What Calyx is

Calyx is an intermediate language for hardware from Cornell. A Calyx
**component** has:

- **cells**: hardware instances such as registers, adders and memories;
- **groups**: named sets of wire assignments that do one step of work and
  signal when they are done;
- **control**: a small program (`seq`, `par`, `if`, `while`) that says in
  which order groups run.

The compiler turns the control program into finite-state machines and emits
SystemVerilog. A component is started with a `go` input and reports `done`.

Groups come in two kinds:

- **Dynamic groups** finish whenever their `done` signal says so. The
  compiler adds handshaking between steps, which costs cycles.
- **Static groups** declare a fixed latency (for example `static<1>`). The
  compiler schedules them exactly, without handshaking.

### 4.2 Writing Calyx from Python (calyx-py)

calyx-py is a Python library that builds Calyx programs. Each group is a
Python `with` block; the control program is built from Python values. A
complete loop that fills memory is about 30 lines
([A.1](#a1-fill-kernel)). Because it is ordinary Python, loops and helper
functions can generate repetitive hardware (for example, one draw unit per
primitive type).

### 4.3 Memories become ports

Compiling with the `external` pass list (`-p external`) turns every memory
marked external into ports on the top-level module: address, write data,
write enable, read data and done. The fill kernel's VRAM came out as:

```
output vram_addr0, vram_content_en, vram_write_en, vram_write_data
input  vram_read_data, vram_done
```

This means **VRAM can be a plain SystemVerilog block RAM**, shared with
other users such as scanout or the CPU's read-back path, while Calyx only
sees a memory interface. It matches the separation the architecture wants:
the GPU's drawing logic doesn't own how memory is built.

### 4.4 Measured cost of control

The test was a loop that writes one value into `len` consecutive bytes, the
core of `rectfill` ([A.1](#a1-fill-kernel)). Filling 100 pixels:

| Version | Cycles | Cycles per pixel |
|---|---|---|
| Two dynamic groups per pixel (write, then increment) | 305 | 3.05 |
| One `static<1>` group per pixel (write and increment together) | 205 | 2.05 |

The remaining extra cycle is the `while` loop testing its condition each
time round. Getting to 1 pixel per cycle would need a pipeline, which is what
Filament is for ([6](#6-filament)).

**Is 2 cycles per pixel fast enough?** A full 128×128 screen is 16,384
pixels. At 2 cycles each and an assumed 100 MHz GPU clock, a full-screen fill
takes about 0.33 ms. A frame at 30 fps is 33 ms, so even drawing every pixel
ten times over uses about 10% of the frame. *From Claude, tentative:* the
first version can use plain Calyx loops and add a Filament pixel pipeline
only if measurements show a need.

## 5. Floating-point units

Calyx ships float units in `primitives/float/`, built on Berkeley HardFloat:

| Primitive | Operation | Latency |
|---|---|---|
| `std_addFN` | add / subtract | 2 cycles |
| `std_mulFN` | multiply | 2 cycles |
| `std_compareFN` | compare | 2 cycles |
| `std_divSqrtFN` | divide / square root | variable |
| `std_fpToInt` | float → integer | 2 cycles |
| `std_intToFp` | integer → float | 2 cycles |

All six build in Verilator without errors once the HardFloat source and its
RISC-V specialization are on the include path. Add and multiply were
simulated with four test pairs, including overflow to infinity and signed
zero. Every result was **bit-identical** to the host CPU's float
arithmetic ([A.2](#a2-float-unit-test)).

The units take a rounding-mode input, so round-to-nearest-even (the IEEE
default) and floor-style conversion for `tline` are both available. The
first version's game does not need GPU floats at all: only `tline`
uses them, and it is not in the first version's API subset.

## 6. Filament

### 6.1 What Filament is

Filament is a hardware language from the same Cornell group. Every signal
has a **timeline type**: the cycles in which it holds a valid value, relative
to a start event. For example, `out: ['G+3, 'G+4] 32` means "a 32-bit value
valid during cycle 3 after the start". The compiler uses an SMT solver to
prove that every component reads its inputs only when they are valid and that
a pipeline can accept a new input as often as it claims. Programs that break
these rules are rejected with an error that points at the line.

### 6.2 What we tried

- The tutorial pipeline (an adder and multiplier with a register chain,
  [A.3](#a3-filament-pipeline-example)) compiled to SystemVerilog. Filament
  emits Verilog directly by default; it can also emit Calyx.
- A deliberately wrong version (an input held for 3 cycles in a pipeline that
  starts every cycle) was rejected with two clear errors naming the
  conflicting lines.
- The generated module has a plain interface: data ports, `go`, `clk` and
  `reset`, with a fixed latency from `go` to the outputs.

### 6.3 Floating point in Filament

Filament offers two kinds of float units:

- `FAdd`, `FSub`, `FMult` written in Filament itself
  (`primitives/math/float.fil`). These are combinational: one operation per
  cycle, with no internal pipeline stages.
- Pipelined FloPoCo units (`primitives/flopoco/`). These need the FloPoCo
  generator, which is not installed, and use FloPoCo's own number format
  internally.

Since the user's decision is to start with Calyx's float units
([2](#2-decisions-this-research-starts-from)), these are noted only as
alternatives.

## 7. How the pieces fit together

![GPU split across SystemVerilog, Calyx, Filament and HardFloat](img/r2-gpu-languages.svg)

- **Command FIFO and VRAM (SystemVerilog).** These are standard FPGA
  structures. The CPU writes command words into the FIFO over memory-mapped
  I/O (MMIO).
- **Decoder and draw loops (Calyx).** Read commands from the FIFO, keep draw
  state, and loop over the pixels of each primitive. Memory commands (write,
  fill, copy, read back) go straight to VRAM.
- **Pixel pipeline (Filament, optional).** Takes spans of pixels and applies
  per-pixel steps (camera, clip, palette, transparency, fill pattern) at one
  pixel per cycle. Only needed if Calyx loops prove too slow
  ([4.4](#44-measured-cost-of-control)).
- **Float units (HardFloat).** Used by Calyx as fixed-latency primitives.

**Connecting Filament to Calyx.** Calyx can declare an outside SystemVerilog
module as a fixed-latency primitive in an `extern` block, for example
`static<4> primitive pipelined_mult[...]` in Calyx's own
`primitives/pipelined.futil`. A Filament-generated module (fixed latency,
`go`, `clk`, `reset`) fits this declaration directly.

**Connecting the FIFO to Calyx.** A FIFO read has a variable wait (the FIFO
may be empty), so it fits a normal dynamic Calyx primitive with `go` and
`done`, declared the same way. *From Claude, tentative; not yet built.*

## 8. Simulation flow

The flow used in every experiment, and proposed for M2:

1. Python (calyx-py) writes a `.futil` Calyx program.
2. `calyx -l ~/src/calyx <file>.futil -b verilog --synthesis -p external`
   produces SystemVerilog.
3. Verilator compiles that with a C++ test bench, which models outside
   memories and checks results.

Each step took seconds for these small designs. *From Claude, tentative:* M2
test benches compare GPU frames with the C reference model's frames pixel for
pixel, as the architecture draft proposes.

## 9. Not yet answered

None. All three were answered after this research was written:

| ID | Investigation | Answer |
|---|---|---|
| R2-I1 | Clock speed Calyx designs reach on the KV260 | *Measured* in M2: the GPU alone meets 100 MHz with 2.9 ns to spare, about 141 MHz ([milestone 2, P7](../planning/milestone2.md#37-p7-fpga-build-check)); inside the whole console it still meets 100 MHz ([milestone 3, P6](../planning/milestone3.md#36-p6-fpga-build-check)) |
| R2-I2 | FPGA resources used by the GPU and float units | *Measured* in M2: 3 141 LUTs (2.7%), 890 flip-flops, 18 block RAMs (12.5%) ([milestone 2, P7](../planning/milestone2.md#37-p7-fpga-build-check)) |
| R2-I3 | Build the FIFO-to-Calyx connection described in [7](#7-how-the-pieces-fit-together) | Built and measured in [R6](r6-gpu-building-blocks.md#5-reading-commands-from-the-fifo-m2-i1), then used by the GPU in M2 |

## 10. Open questions

None. Answered (*from user*, 2026-12-19):

- The first version skips the Filament pixel pipeline and uses plain Calyx
  loops. Filament is added only when measurements show a need
  ([4.4](#44-measured-cost-of-control)).
- Calyx and Filament are added to the repo as **git submodules**, pinned to
  the commits tested here.

## Appendix A. Experiment details

All experiments ran in a scratch directory; nothing was added to the repo.

### A.1 Fill kernel

Fixed-latency version (2.05 cycles per pixel):

```python
import calyx.builder as cb

prog = cb.Builder()
m = prog.component("main")
start, length, val = m.input("start", 8), m.input("len", 8), m.input("val", 8)
mem = m.seq_mem_d1("vram", 8, 256, 8, is_external=True)
i = m.reg(8, "i")
addr, lt, inc = m.add(8, "addr"), m.lt(8, "lt"), m.add(8, "inc")

with m.group("init") as init:
    i.in_ = 0; i.write_en = cb.HI; init.done = i.done
with m.comb_group("cond") as cond:
    lt.left = i.out; lt.right = length
# One fixed 1-cycle step: write the pixel and bump i together.
with m.static_group("body", 1) as body:
    addr.left = start; addr.right = i.out
    mem.addr0 = addr.out; mem.write_data = val
    mem.write_en = cb.HI; mem.content_en = cb.HI
    inc.left = i.out; inc.right = 1
    i.in_ = inc.out; i.write_en = cb.HI
m.control += [init, cb.while_with(cb.CellAndGroup(lt, cond), body)]
prog.program.emit()
```

The C++ test bench modelled the memory with a one-cycle `done`, filled
`vram[10..110)` with 7, and checked all 256 bytes.

### A.2 Float unit test

A SystemVerilog wrapper instantiated `std_addFN` and `std_mulFN` with
IEEE single precision (`expWidth` 8, `sigWidth` 24) and round-to-nearest-even.
Results:

| a | b | a + b | a × b | Cycles |
|---|---|---|---|---|
| 1.5 | 2.25 | 3.75 | 3.375 | 2 |
| −3 | 0.1 | −2.9 | −0.3 | 2 |
| 1e20 | 1e20 | 2e20 | +∞ | 2 |
| 0 | −0 | 0 | −0 | 2 |

Each result matched the host's `float` result bit for bit.

### A.3 Filament pipeline example

From Filament's `examples/tut-pipe.fil`. Inputs are valid in cycle 0; the
output is valid in cycle 3; a new input can start every cycle (`'G: 1`).

```
comp main<'G: 1>(
    go: interface['G],
    op: ['G+3, 'G+4] 1,
    left: ['G, 'G+1] 32,
    right: ['G, 'G+1] 32,
) -> (out: ['G+3, 'G+4] 32) {
    A := new Add[32];
    M := new FastMult[32];
    m0 := M<'G>(left, right);
    a0 := A<'G>(left, right);
    r0 := new Register[32]<'G, 'G+2>(a0.out);
    r1 := new Register[32]<'G+1, 'G+3>(r0.out);
    r2 := new Register[32]<'G+2, 'G+4>(r1.out);
    mx := new Mux[32]<'G+3>(op, r2.out, m0.out);
    out = mx.out;
}
```

Changing `op` to be valid in `['G, 'G+3]` made the compiler report that the
input is held for 3 cycles while the pipeline starts every cycle.
