# R3: RISC-V core and toolchain

Status: research complete for what can be tested without Vivado. Feeds
milestone M3 (whole console in simulation) and M5 (game on the board).

**Provenance and status labels used in this document**

- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude during research; not decided until the
  user agrees.
- *Assumed* / *tentative* / *open*: we are proceeding on it but might change
  our minds / a leaning, not yet agreed / not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. Candidate cores](#3-candidate-cores)
- [4. CV32E40P in detail](#4-cv32e40p-in-detail)
  - [4.1 Interface](#41-interface)
  - [4.2 Floating-point unit](#42-floating-point-unit)
  - [4.3 Simulation result](#43-simulation-result)
  - [4.4 Divide and square root hang in Verilator](#44-divide-and-square-root-hang-in-verilator)
- [5. Toolchain](#5-toolchain)
- [6. Matching the C reference model bit for bit](#6-matching-the-c-reference-model-bit-for-bit)
- [7. Proposed CPU subsystem](#7-proposed-cpu-subsystem)
- [8. Not yet answered](#8-not-yet-answered)
- [9. Open questions](#9-open-questions)
- [Appendix A. Experiment details](#appendix-a-experiment-details)
- [Appendix B. Sources](#appendix-b-sources)

## 1. Question and short answer

**Question:** which RISC-V core with hardware single-precision float
(the F extension) should run pico-f8 games, and which compiler toolchain?

**Short answer:**

- *From Claude, tentative:* **CV32E40P** from the OpenHW Group. It is plain
  SystemVerilog (no extra build tools), is described by OpenHW as verified and fully compliant, includes
  an F-extension FPU behind one parameter, and talks to memory over a simple
  request/grant interface ([3](#3-candidate-cores), [4](#4-cv32e40p-in-detail)).
- It built in Verilator with the FPU enabled and ran a C float program whose
  results matched the host bit for bit ([4.3](#43-simulation-result)).
- **One problem:** the divide/square-root unit hangs in our Verilator
  simulation. Compiling with `-mno-fdiv` avoids it, at a cost in code size and
  speed ([4.4](#44-divide-and-square-root-hang-in-verilator)).
- **Toolchain:** GCC with `rv32imf` libraries is available both as an Ubuntu
  package and as a prebuilt xPack download ([5](#5-toolchain)).
- **Exact matching needs care:** the RISC-V build and the desktop reference
  model must disable fused multiply-add and share their math functions
  ([6](#6-matching-the-c-reference-model-bit-for-bit)).

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| Game code runs on a RISC-V softcore in the PL with hardware single-precision float (RV32IMF) | Architecture draft; confirmed by user 2026-12-19 | Decided |
| The draft named VexRiscv as an example ("e.g. VexRiscv") | Architecture draft (author unclear) | Example only, not a decision |
| `float` is used for game math; no fixed point | From user (2026-12-03) | Decided |
| Use off-the-shelf parts for the first pass | From user (2026-12-19) | Decided |
| Bare metal on the core, no OS | Architecture draft | Assumed |

## 3. Candidate cores

Only cores with the F extension qualify. PicoRV32, SERV, Ibex and Hazard3
have none; NEORV32 only has Zfinx (floats in the integer registers), which
GCC's standard `rv32imf` libraries can't use.

| | CV32E40P | VexRiscv | VexiiRiscv |
|---|---|---|---|
| Language | SystemVerilog | SpinalHDL (Scala), generates Verilog | SpinalHDL (Scala), generates Verilog |
| Build needs | Nothing beyond a simulator | JDK + sbt; may need unreleased SpinalHDL | JDK + sbt |
| F extension | `FPU=1` parameter | `FpuPlugin`; **requires the data cache** | `--with-rvf` |
| Memory interface | OBI (simple request/grant) | Simple, AXI4, Avalon, Wishbone, tightly-coupled memory | AXI4, Wishbone, TileLink |
| Verification | "Fully compliant", verified by OpenHW | Passes RISC-V compliance tests | Not stated |
| Published FPU size | ASIC only: 93 kGE with FPU | Standalone 32-bit FPU on Artix-7: about 1,800–2,100 LUTs, 135–205 MHz | Not published |
| Tried here | Yes ([4.3](#43-simulation-result)) | No | No |

*From Claude, tentative:* choose CV32E40P. The deciding factors are that it
needs no Scala/Java build step (simpler for a reviewer to follow), its FPU
doesn't force a data cache, and its interface connects directly to block RAM.
VexRiscv's FPU numbers suggest it would be smaller, so it remains the
fallback if the chip runs short of space ([8](#8-not-yet-answered)).

## 4. CV32E40P in detail

### 4.1 Interface

The top module `cv32e40p_top` has two memory ports, one for instructions and
one for data. Each uses the OBI protocol: the core raises `req` with an
address; the memory raises `gnt` to accept it; read data returns later with
`rvalid`. A block RAM that always grants and answers one cycle later is a
complete implementation (that is what the test bench did,
[Appendix A](#appendix-a-experiment-details)). Other inputs set the boot
address, interrupt lines and debug; most are tied to constants.

### 4.2 Floating-point unit

- Enabled with `FPU=1`. The FPU is CVFPU (formerly FPnew) v0.8.1, copied
  into the repo under `rtl/vendor/`; divide and square root use a unit taken
  from T-Head's OpenE906 core.
- Single precision only. Uses a separate set of 32 float registers.
- `FPU_ADDMUL_LAT` and `FPU_OTHERS_LAT` add pipeline stages. The default is 0
  (purely combinational), which the manual notes limits clock speed; FPGA
  builds will likely want 1 or 2 ([8](#8-not-yet-answered)).
- Software must set `mstatus.FS` before the first float instruction,
  otherwise float instructions trap as illegal. The startup code does this.
- The manual states Vivado synthesis is supported; the user supplies a
  clock-gating cell for the FPGA.

### 4.3 Simulation result

Built with Verilator 5.032 from the repo's `cv32e40p_fpu_manifest.flist`
plus the simulation clock gate, with `FPU=1`. One Verilator check had to be
waived (`BLKANDNBLK`, on the performance-counter registers).

A test program loaded at address 0 did float add, subtract, multiply,
compare, int↔float conversion and moves in a loop, then wrote the result to
an output register:

| | Result word | Integer result |
|---|---|---|
| Simulated CV32E40P | `c5935d23` | −75450 |
| Host x86 (same C, same flags) | `c5935d23` | −75450 |

It ran in 1,626 cycles.

### 4.4 Divide and square root hang in Verilator

A program using `fsqrt.s` stopped fetching instructions at the first
square root; `fdiv.s` uses the same unit. Building with randomized initial
register values did not help. The cause was later found to be the test bench's reset
([R3-I1](#8-not-yet-answered)).

**Workaround:** GCC's `-mno-fdiv` option makes the compiler call software
routines for division and square root instead of emitting those instructions.
With it, the same program ran and matched the host exactly (`43520209`,
integer 3360). Costs: the binary grew from 164 bytes to 12.9 KB (the
software routines), and the program took 39,368 cycles; the hardware
version's cycle count is unknown because it hangs.

## 5. Toolchain

| Option | Version | Notes |
|---|---|---|
| Ubuntu package `gcc-riscv64-unknown-elf` with `picolibc-riscv64-unknown-elf` | 14.2.0 / 1.8.10 (Ubuntu 26.04) | Needs `sudo apt install`; not yet tried |
| xPack `riscv-none-elf-gcc` prebuilt download | 15.2.0 | Tried: has `rv32imf_zicsr/ilp32f` libraries; no install needed |

Compiler flags used: `-march=rv32imf_zicsr -mabi=ilp32f -O2
-ffp-contract=off -fno-math-errno`, plus `-mno-fdiv` while
[R3-I1](#8-not-yet-answered) was open; [R7](r7-console-cpu.md#4-divide-and-square-root-m3-i1) found the fix, so it is no longer needed.

## 6. Matching the C reference model bit for bit

The plan compares the hardware's frames with a C reference model that runs on
the desktop. Game code is compiled twice, once for RISC-V and once for x86,
and both must compute the same numbers or the frames diverge. Two hazards:

1. **Fused multiply-add.** By default GCC turned `x * a + b` into one
   `fmadd.s` instruction on RISC-V, which rounds once instead of twice. x86
   code without FMA rounds twice. **Both builds need `-ffp-contract=off`.**
2. **Math library functions.** `sinf`, `cosf`, `atan2f` and friends come from
   different libraries on each side (glibc on the desktop, picolibc or newlib
   on RISC-V) and may differ in the last bit. *From Claude, tentative:* the
   SDK provides its own `pf8_sin`, `pf8_cos`, `pf8_atan2` and so on, written
   in C and compiled for both, so the same code runs everywhere. Basic
   operations (+, −, ×, ÷, √) are exactly rounded by IEEE rules and already
   match.

## 7. Proposed CPU subsystem

![CPU subsystem: CV32E40P, address decoder, program RAM, cart buffer, MMIO registers](img/r3-cpu-subsystem.svg)

*From Claude, tentative.* Both core ports go through one address decoder to:

- **program RAM**: code and data, loaded by the PS while the core is held in
  reset;
- **cart buffer**: the whole `.pf8` file, read-only;
- **MMIO registers**: the GPU's command FIFO, input, a timer and a debug
  print register.

This matches the architecture draft's memory map (program RAM at
`0x0000_0000`, MMIO at `0x1000_0000`). The test bench used exactly this
shape with one RAM and two output registers.

## 8. Not yet answered

None. All three are answered in [R7](r7-console-cpu.md):

- **R3-I1** (divide and square root hang): a test-bench bug; reset must
  *fall*. Hardware divide works and matches the PC
  ([R7, 4](r7-console-cpu.md#4-divide-and-square-root-m3-i1)).
- **R3-I2** (FPGA size and clock): about 10% of the chip's logic, and at
  most about 68 MHz with the FPU
  ([R7, 10](r7-console-cpu.md#10-the-core-on-the-fpga-m3-i7)).
- **R3-I3** (program RAM): 19 KB plus 256 bytes of stack for the game
  ([R7, 7](r7-console-cpu.md#7-the-game-on-the-core-m3-i5)).

## 9. Open questions

None. Answered (*from user*, 2026-12-19):

- The core is **CV32E40P** ([3](#3-candidate-cores)).
- The compiler is GCC from the pinned **xPack** download, fetched by a
  setup script.
- The SDK supplies its own math functions, so the desktop and RISC-V
  builds match exactly
  ([6](#6-matching-the-c-reference-model-bit-for-bit)).

## Appendix A. Experiment details

All experiments ran in a scratch directory; nothing was added to the repo.

- CV32E40P checkout: `openhwgroup/cv32e40p` at `b353438` (2026-10-12).
- Verilator command:

  ```
  verilator --cc --exe --build -Wno-fatal -Wno-lint -Wno-style \
    -Wno-MULTIDRIVEN -Wno-UNOPTFLAT -Wno-BLKANDNBLK \
    --top-module cv32e40p_top -GFPU=1 -f fpu.f \
    bhv/cv32e40p_sim_clock_gate.sv tb.cpp
  ```

  `fpu.f` is `cv32e40p_fpu_manifest.flist` with `DESIGN_RTL_DIR` expanded.
- Test bench: one 64 KB array for both ports; `gnt` always 1, `rvalid` one
  cycle after each request. A store to `0x1000_0000` records an output word;
  a store to `0x1000_0004` ends the run.
- Startup code: set the stack pointer, set `mstatus.FS`, call `main`, write
  its return value to the exit register.
- Test program loop (100 iterations): `x = x * 1.0625f + 0.125f;
  if (x > 8.0f) x = x / 3.0f; acc += sqrtf(x);` — and a variant replacing the
  division and square root with multiplies and an int-to-float conversion.

## Appendix B. Sources

- CV32E40P user manual: <https://docs.openhwgroup.org/projects/cv32e40p-user-manual/en/latest/>
  (introduction, integration parameters, FPU chapter)
- CV32E40P repository: <https://github.com/openhwgroup/cv32e40p>
- VexRiscv README (FPU plugin and its standalone FPU results):
  <https://github.com/SpinalHDL/VexRiscv>
- VexiiRiscv documentation: <https://spinalhdl.github.io/VexiiRiscv-RTD/master/VexiiRiscv/>
- xPack RISC-V GCC: <https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack>
