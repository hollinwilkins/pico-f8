# pico-f8 plan: overview of the first version

Status: M1–M4 are done: on the board, the GPU's frames reach HDMI and the
recorded game plays at 60 fps ([milestone4.md](milestone4.md)). In M5,
the game runs on the board's CPU and is playable through the KVM (P1–P3
done; P4, long runs, next: [milestone5.md](milestone5.md)); M6
is an outline only and will be designed at the check-in before it starts.

**Provenance and status labels used in this plan**

- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude; not decided until the user agrees.
- *From research*: measured or documented in a research document; the
  document is linked.
- *Assumed* / *tentative* / *open*: we are proceeding on it but might change
  our minds / a leaning, not yet agreed / not decided.

## Contents

- [1. What the first version is](#1-what-the-first-version-is)
- [2. How the work proceeds](#2-how-the-work-proceeds)
- [3. Milestones](#3-milestones)
  - [3.1 M1: the game on the desktop](#31-m1-the-game-on-the-desktop)
  - [3.2 M2: the GPU subset in simulation](#32-m2-the-gpu-subset-in-simulation)
  - [3.3 M3: the whole console in simulation](#33-m3-the-whole-console-in-simulation)
  - [3.4 M4: video on the board](#34-m4-video-on-the-board)
  - [3.5 M5: the game on the board](#35-m5-the-game-on-the-board)
  - [3.6 M6: sound](#36-m6-sound)
- [4. Decisions this plan starts from](#4-decisions-this-plan-starts-from)
- [5. Design shared by all milestones](#5-design-shared-by-all-milestones)
  - [5.1 The reference model is the source of truth](#51-the-reference-model-is-the-source-of-truth)
  - [5.2 Repository layout](#52-repository-layout)
  - [5.3 Pinned tools](#53-pinned-tools)
- [6. Open questions](#6-open-questions)
- [Appendix A. Research documents](#appendix-a-research-documents)

## 1. What the first version is

pico-f8 is a hardware fantasy console in the style of PICO-8, built on an
AMD Kria KV260 board. Its design is in [architecture.md](../architecture.md):
games are written in C, run on a RISC-V processor built in the board's FPGA
(the "PL"), and draw through a graphics processor (GPU) written in Calyx.
The board's ARM cores (the "PS") run Linux and act as the system
controller.

*From user:* the first version is complete when **a small original
road-crossing game runs on the board, shown on HDMI, played with a
keyboard, with sound**. Only the parts of the console that game needs are
built. Features it does not need become later milestones.

*From user:* in this first pass Claude builds everything, using
off-the-shelf parts where possible, and the project owner reviews the code
to learn. The owner may later rebuild some hardware parts with Claude's
guidance.

## 2. How the work proceeds

*From user:*

1. Each milestone has its own document, `milestone{n}.md` in this folder.
2. Milestones are done one at a time, in order.
3. Before a milestone starts, we discuss its open questions and any new
   research it needs, and its document is brought up to date.
4. Nothing is built for a milestone until that check-in is done.

## 3. Milestones

![Milestones M1 to M6 in order, grouped by where they run](img/overview-milestones.svg)

*From user:* simulation first, then the board, with sound last. Each
milestone ends with something that can be shown working.

### 3.1 M1: the game on the desktop

Build the tools, the C SDK, a C **reference model** of the GPU (a program
that does exactly what the GPU hardware will do), a desktop runtime, and
the game itself. The game is played in a desktop window, silent.

Done when: the game is playable on the desktop, and recorded runs replay
to identical frames. Details: [milestone1.md](milestone1.md).

### 3.2 M2: the GPU subset in simulation

Build the part of the GPU the game needs in Calyx and SystemVerilog, and
run it in the Verilator simulator. Feed it the game's recorded GPU commands
from M1.

Done when: every simulated frame matches the reference model's frame pixel
for pixel. Design: [milestone2.md](milestone2.md).

### 3.3 M3: the whole console in simulation

Add the RISC-V processor (CV32E40P), its memory and registers, and the
RISC-V side of the SDK. The game is compiled for RISC-V, packed into a
`.pf8` cart file, and run in simulation with recorded keyboard input.

Done when: the simulated console produces the same frames as the desktop
run of the same input. Designed: [milestone3.md](milestone3.md). Built:
all 948 frames match, and the whole console meets 100 MHz on the FPGA
([guide](../console-hardware.md)).

### 3.4 M4: video on the board

Install Vivado, build designs for the board, and add the scanout block that
sends pixels straight into the PS DisplayPort controller. First a test
pattern, then GPU frames driven by recorded commands, appear on HDMI.

Done when: a GPU-drawn game frame shows on the HDMI output, checked through
the KVM. Researched: [R8](../research/r8-video-on-the-board.md), where a PL
test pattern already reached HDMI. Designed and built:
[milestone4.md](milestone4.md); guide:
[video-hardware.md](../video-hardware.md).

Done: *measured,* game frames 1, 2, 60, 120, 500 and 948 checked on HDMI
through the KVM, and all 948 frames played at 60.00 fps with no late
frames.

### 3.5 M5: the game on the board

Put the RISC-V processor on the board and write the PS console daemon,
which loads the cart and passes keyboard input to the console.

Done when: the game is playable on HDMI with the keyboard. Outline:
[milestone5.md](milestone5.md).

### 3.6 M6: sound

Research sound (R9) first, then build the sound unit the game needs, check
it in simulation against the reference model, and play it over HDMI.

Done when: the game on the board has sound. Outline:
[milestone6.md](milestone6.md).

## 4. Decisions this plan starts from

All *from user* unless marked; the research documents
([Appendix A](#appendix-a-research-documents)) give the evidence.

| Topic | Decision | Source |
|---|---|---|
| Game language | C only, no Lua | brainstorm |
| Game | Small, original road-crossing game | brainstorm |
| Input | Keyboard only (USB, or the KVM's keyboard) | brainstorm |
| Frame rate | 60 fps | [R1](../research/r1-pico8-behaviour.md) |
| PICO-8 fidelity | Exact matching does not matter; R1's proposals for unspecified behaviour are accepted | [R1](../research/r1-pico8-behaviour.md) |
| GPU languages | Calyx (via calyx-py); Filament only when measurements show pipelining is needed | [R2](../research/r2-calyx-filament.md) |
| Calyx and Filament | Git submodules, pinned | [R2](../research/r2-calyx-filament.md) |
| RISC-V core | CV32E40P, RV32IMF | [R3](../research/r3-riscv-core.md) |
| Compiler | Pinned xPack GCC | [R3](../research/r3-riscv-core.md) |
| Float matching | Both builds use `-ffp-contract=off`; the SDK has its own math functions | [R3](../research/r3-riscv-core.md) |
| Vivado | 2026.x with the free yearly licence | [R4](../research/r4-kv260-workflow.md) |
| Generated files | Bitstreams and overlays are build outputs, not committed | [R4](../research/r4-kv260-workflow.md) |
| Desktop runtime | Runs on Linux and macOS; GLFW 3 and WebGPU, built with CMake the same way as [scriblz](https://codeberg.org/scriblz/scriblz) | [M1](milestone1.md#47-desktop-build-setup) |
| Game and art | The hedgehog road-crossing game; art drawn as PNG images | [M1](milestone1.md#45-the-game) |
| Architecture draft | Updated to match this plan | [architecture.md](../architecture.md) |
| Video path | Direct PL → DisplayPort live input; try R5's Option B first; going through memory only after the direct options are really exhausted | [R5](../research/r5-dp-live-video.md) |

## 5. Design shared by all milestones

### 5.1 The reference model is the source of truth

*From Claude, tentative.* Every hardware step is checked against software
that already works:

- The desktop runtime (M1) can save two recordings of any run: the
  **input log** (button state per frame) and the **command trace** (every
  GPU command word the game sent). It also saves the frames.
- M2 feeds the command trace to the simulated GPU and compares frames.
- M3 feeds the input log to the simulated console and compares frames.
- M4 and M5 replay the same recordings on the board.

For this to work, a run must be fully determined by its input log: the
game's time and random numbers come from the frame count and a fixed seed,
never from the wall clock ([milestone1.md](milestone1.md) covers this).

### 5.2 Repository layout

*From Claude, tentative.* Folders are added when a milestone first needs
them.

| Folder | Contents | First used |
|---|---|---|
| `sdk/` | `pf8.h`, `pf8g.h` and the SDK library | M1 |
| `refmodel/` | GPU reference model in C | M1 |
| `desktop/` | Desktop runtime (window, keyboard, recording) | M1 |
| `tools/` | Asset converter, frame compare, trace tools | M1 |
| `game/` | The road-crossing game: code and assets | M1 |
| `hw/gpu/` | GPU: calyx-py sources and SystemVerilog | M2 |
| `hw/sim/` | Verilator test benches | M1 (smoke test) |
| `hw/console/` | The console around the GPU: CV32E40P, RAMs, bus, registers | M3 |
| `hw/video/` | Scanout and the two-clock display buffer | M4 |
| `hw/board/` | The board design: top module, registers, Vivado Tcl scripts, overlays | M4 |
| `hw/experiments/` | Research experiments (R6–R8), kept to be re-run | R6 |
| `ps/` | Programs that run on the board's Linux | M4 |
| `third_party/` | Submodules: Calyx, Filament, CV32E40P | M1 / M3 |
| `scripts/` | Setup, board-control, KVM and frame-check scripts | — |

### 5.3 Pinned tools

*From research*, with the versions tested:

| Tool | Version | How we get it |
|---|---|---|
| Calyx compiler and calyx-py | commit `e1bca4b` (0.7.1) | submodule, built by a setup script |
| Filament | commit `3c17db5` | submodule; only when first needed |
| Verilator | 5.032 | Ubuntu package (installed) |
| RISC-V GCC | xPack 15.2.0 | downloaded by a setup script |
| CV32E40P | commit `b353438` | submodule (M3) |
| wgpu-native | v29.0.1.1 | prebuilt, downloaded by CMake |
| GLFW | 3.4 | built from source by CMake |
| libpng | v1.6.58 | built from source by CMake |
| `hw_gutil.h` | scriblz `6a7d775` | copied into `third_party/` |
| Ninja | Ubuntu package | installed by the owner |
| Vivado | 2026.2 | installed during M2 with the owner's AMD account; free BASIC licence tier (*from user*) |

## 6. Open questions

None at this level. Each milestone document has its own.

## Appendix A. Research documents

| ID | Document | Topic |
|---|---|---|
| R1 | [r1-pico8-behaviour.md](../research/r1-pico8-behaviour.md) | PICO-8 behaviour the first version needs |
| R2 | [r2-calyx-filament.md](../research/r2-calyx-filament.md) | Calyx and Filament for the GPU |
| R3 | [r3-riscv-core.md](../research/r3-riscv-core.md) | RISC-V core and toolchain |
| R4 | [r4-kv260-workflow.md](../research/r4-kv260-workflow.md) | Building and loading PL designs on the KV260 |
| R5 | [r5-dp-live-video.md](../research/r5-dp-live-video.md) | Live video into the DisplayPort controller |
| R6 | [r6-gpu-building-blocks.md](../research/r6-gpu-building-blocks.md) | GPU building blocks in Calyx: FIFO connection, command choice, cycles per pixel, simulation speed (M2 check-in) |
| R7 | [r7-console-cpu.md](../research/r7-console-cpu.md) | The console CPU in simulation: divide and square root, bus waits, start-up and C library, simulation speed, program RAM size, UltraRAM, CV32E40P on the FPGA (M3 check-in) |
| R8 | [r8-video-on-the-board.md](../research/r8-video-on-the-board.md) | Video on the board: a minimal Tcl design, PL addresses, the live-video signals, the driver's live code, and switching the DisplayPort controller to live video (M4 check-in) |
| R9 | not yet written | Sound; researched just before M6 |
