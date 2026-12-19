# pico-f8 plan: overview of the first version

Status: draft for review (step 4 of the workflow). Milestone M1 is
proposed in detail. M2–M6 are outlines only and will be designed at the
check-in before each one starts.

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
- [6. Where this plan differs from the architecture draft](#6-where-this-plan-differs-from-the-architecture-draft)
- [7. Open questions](#7-open-questions)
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
for pixel. Outline: [milestone2.md](milestone2.md).

### 3.3 M3: the whole console in simulation

Add the RISC-V processor (CV32E40P), its memory and registers, and the
RISC-V side of the SDK. The game is compiled for RISC-V, packed into a
`.pf8` cart file, and run in simulation with recorded keyboard input.

Done when: the simulated console produces the same frames as the desktop
run of the same input. Outline: [milestone3.md](milestone3.md).

### 3.4 M4: video on the board

Install Vivado, build designs for the board, and add the scanout block that
sends pixels straight into the PS DisplayPort controller. First a test
pattern, then GPU frames driven by recorded commands, appear on HDMI.

Done when: a GPU-drawn game frame shows on the HDMI output, checked through
the KVM. Outline: [milestone4.md](milestone4.md).

### 3.5 M5: the game on the board

Put the RISC-V processor on the board and write the PS console daemon,
which loads the cart and passes keyboard input to the console.

Done when: the game is playable on HDMI with the keyboard. Outline:
[milestone5.md](milestone5.md).

### 3.6 M6: sound

Research sound (R6) first, then build the sound unit the game needs, check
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
| `hw/cpu/` | CPU subsystem around CV32E40P | M3 |
| `hw/board/` | Vivado Tcl scripts, overlays | M4 |
| `ps/` | Programs that run on the board's Linux | M4 |
| `third_party/` | Submodules: Calyx, Filament, CV32E40P | M1 / M3 |
| `scripts/` | Setup and board-control scripts (exists) | — |

### 5.3 Pinned tools

*From research*, with the versions tested:

| Tool | Version | How we get it |
|---|---|---|
| Calyx compiler and calyx-py | commit `e1bca4b` (0.7.1) | submodule, built by a setup script |
| Filament | commit `3c17db5` | submodule; only when first needed |
| Verilator | 5.032 | Ubuntu package (installed) |
| RISC-V GCC | xPack 15.2.0 | downloaded by a setup script |
| CV32E40P | commit `b353438` | submodule (M3) |
| Vivado | 2026.x | installed by the owner with their AMD account (M4) |

## 6. Where this plan differs from the architecture draft

[architecture.md](../architecture.md) was written before the research and
these decisions. It differs from this plan in these places:

- RISC-V core: VexRiscv → CV32E40P.
- PS input: USB gamepads → keyboard for the first version.
- Frame rate: "30 or 60" → 60.
- Its *Milestones* section is replaced by [section 3](#3-milestones).
- Video: the plan now records that going through memory is a last resort.

## 7. Open questions

- **OV-Q1.** Should [architecture.md](../architecture.md) be updated now to
  match [section 6](#6-where-this-plan-differs-from-the-architecture-draft)?
  It also has an uncommitted change from 2026-12-03 of unknown origin (not
  the owner's) that adds a "PS software — Linux" section; its content
  matches the owner's decision that the PS runs Linux. *From Claude,
  tentative: yes, starting from that change.*

## Appendix A. Research documents

| ID | Document | Topic |
|---|---|---|
| R1 | [r1-pico8-behaviour.md](../research/r1-pico8-behaviour.md) | PICO-8 behaviour the first version needs |
| R2 | [r2-calyx-filament.md](../research/r2-calyx-filament.md) | Calyx and Filament for the GPU |
| R3 | [r3-riscv-core.md](../research/r3-riscv-core.md) | RISC-V core and toolchain |
| R4 | [r4-kv260-workflow.md](../research/r4-kv260-workflow.md) | Building and loading PL designs on the KV260 |
| R5 | [r5-dp-live-video.md](../research/r5-dp-live-video.md) | Live video into the DisplayPort controller |
| R6 | not yet written | Sound; researched just before M6 |
