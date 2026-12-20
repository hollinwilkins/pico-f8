# pico-f8 architecture

Status: draft. This records the decisions made so far and proposes the
designs that follow from them. Sections marked **Proposed** still need review.
The build order, and which features the first version includes, are in the
plan: [planning/overview.md](planning/overview.md).

## Goal

A hardware fantasy console with the capabilities of PICO-8 (including the
0.2.x additions), running on an AMD Kria KV260:

- Games are written in **C** (no Lua anywhere) against the pico-f8 C SDK.
- Game code runs on a **RISC-V softcore** in the programmable logic (PL).
- Drawing is done by a **custom graphics processor written in Calyx**
  (via the calyx-py builder). The CPU drives it with an immediate-mode
  command queue.
- Sound is produced by a **hardware sound unit** with PICO-8's SFX/music model.
- The ARM cores (PS) act as the **system controller**: boot, cart loading,
  display setup and input (a keyboard in the first version, gamepads later).
  Later we revisit moving these into the PL.

Non-goals: running `.p8` carts or Lua code; copying PICO-8's proprietary
assets (boot screen, editors, runtime).

## Decisions

| Topic | Decision |
|---|---|
| Game language | C only |
| API prefixes | `pf8g_` GPU, `pf8s_` sound unit, `pf8_` everything else in the SDK; each layer documented separately |
| Numbers | `float` (hardware single precision) replaces PICO-8's 16.16 fixed point; no fixed-point type. Integers wherever they fit naturally (colours, sprite/SFX indices, flags, bitfields, sizes) |
| CPU ↔ GPU | Direct MMIO writes into a hardware command FIFO (CPU stalls when full) |
| Cart file | Custom `.pf8` container with assets and RISC-V machine code |
| PS role | Boot, cart loading, display setup, input: keyboard in the first version, gamepads later (revisit later) |
| Feature level | PICO-8 including 0.2.x additions |
| GPU language | Calyx, generated with calyx-py; Filament for pipelined logic, only once measurements show it is needed |
| RISC-V core | CV32E40P (OpenHW), RV32IMF |
| RISC-V compiler | GCC from a pinned xPack download |
| Frame rate | 60 fps |
| Video path | PL scanout straight into the DisplayPort live input; going through DDR memory only if every direct option fails |
| Desktop runtime | GLFW 3.4 window drawn with WebGPU (wgpu-native), built with CMake the same way as scriblz; runs on Linux and macOS |
| PS software | Linux, for ease of development; move work into the PL later |

## System overview

```
        ┌─────────────────── PS (ARM Cortex-A53) ───────────────────┐
        │ boot · bitstream · cart loader · DP setup · keyboard      │
        └──────┬─────────────────────────────────────────┬──────────┘
               │ AXI: program RAM, cart buffer,          │ DP live
               │ input regs, CPU reset                   │ video + audio
 ┌─────────────┼─────────────────── PL ──────────────────┼─────────────┐
 │             ▼                                         │             │
 │  ┌───────────────────┐  cmd FIFO  ┌─────────────────┐ │ ┌─────────┐ │
 │  │ RISC-V RV32IMF    │───────────▶│ GPU (Calyx)     │─┼▶│ scanout │ │
 │  │ program RAM       │◀─ status ──│ VRAM · draw     │ │ │ (SV)    │ │
 │  │ cart buffer       │            │ state regs      │ │ └─────────┘ │
 │  └─────────┬─────────┘            └─────────────────┘ │             │
 │            │ regs      ┌─────────────────┐            │             │
 │            └──────────▶│ sound unit      │── audio ───┘             │
 │                        │ SFX/music memory│                          │
 │                        └─────────────────┘                          │
 └─────────────────────────────────────────────────────────────────────┘
```

### Separation of concerns

The GPU is **only** a GPU: it draws into its own memory and hands finished
frames to scanout. It knows nothing about carts, sound, input, save data or
the CPU's memory. Its single interface is the command FIFO (plus a status
register). The same applies to the sound unit for audio.

Everything that ties the console together lives in software on the RISC-V
core (the C SDK runtime) or on the PS:

- **Cart loading:** the PS loads code into program RAM and the whole `.pf8`
  into a cart buffer. The SDK runtime then parses the cart and uploads asset
  sections to the GPU and sound unit using their ordinary commands.
- **PICO-8-style address map:** `pf8_peek`/`pf8_poke` over a single 64 KB
  address space is an SDK feature. The library routes each address range to
  the device that owns it (GPU VRAM, sound memory, or CPU RAM).
- **Save data, input, timers:** CPU-side RAM and registers; the GPU never
  sees them.

### Partitioning between Calyx and SystemVerilog

Calyx assumes one clock domain and has no first-class bus interfaces, so:

- **Calyx:** GPU command decoder, primitive units, pixel pipeline; likely the
  sound unit's sequencer and voices too.
- **SystemVerilog:** MMIO/AXI bridges, the command FIFO's CPU-facing side,
  video timing, scanout and upscaling, clock-domain crossings, top level.

## Graphics processor — Proposed

### Video memory (VRAM)

64 KB of on-chip memory owned by the GPU. It has no fixed layout: base
registers tell the GPU where each graphics resource lives, which is also how
the 0.2.x remapping features work.

| Resource | Base register | Default (set by the SDK) |
|---|---|---|
| Sprite sheet (128×128, 4 bpp) | sprite base | `0x0000` |
| Map (8-bit cells) | map base, map width | `0x2000`, 128 |
| Sprite flags (used for map `layers` filtering) | flags base | `0x3000` |
| Font | font base | `0x5600` |
| Draw target / screen (128×128, 4 bpp) | screen base | `0x6000` |

The defaults mirror PICO-8's layout so `pf8_peek`/`pf8_poke` addresses
behave as PICO-8 programmers expect, but the GPU does not depend on them.
Unused regions (including `0x8000–0xFFFF`) are free for alternate screens,
sprite sheets or maps.

### Draw state

Held in GPU registers and changed only by commands: camera, clip rectangle,
current colour, draw palette, transparency mask, fill pattern and flags,
secondary palette, bitplane masks, resource base registers. Display state
(screen palette, per-scanline palette selection, screen mode) is passed to
scanout with each frame.

### Command interface

The CPU writes 32-bit words to a single MMIO address that feeds the command
FIFO. Each command is a header word followed by argument words:

```
header: [31:24] opcode  [23:16] word count  [15:0] opcode-specific flags
```

Each command's arguments use the data type that suits it. Pixel coordinates,
colours, indices and sizes are integers: the API takes `int`, and user code
converts from `float` where it needs to. Coordinates are signed 16-bit,
packed two per word. Commands that need fractional values (e.g. `tline`
texture coordinates and steps) carry IEEE-754 single-precision floats, one
per word, and the GPU does that arithmetic in floating-point hardware. There
is no fixed-point format anywhere in the system.

### Floating-point units

The GPU starts with Calyx's built-in floating-point primitives. Later we
replace them with units built in this project, to learn how they work
inside; keeping the interface the same makes that a drop-in swap.

- Needed: add/subtract, multiply, and float-to-int floor conversion, single
  precision. To check: which of these Calyx provides, and their latency.
- Pipelined; per-pixel `tline` coordinates are computed as
  `start + i × step` rather than accumulated, so successive pixels have no
  dependency on each other and the pipeline stays full.
- Simplifications to decide when designing them: subnormal handling
  (flush to zero?), rounding modes (round-to-nearest-even only?),
  NaN/infinity behaviour.

A status register exposes FIFO free space and an idle flag; `pf8g_sync()`
spins until the GPU is idle. Memory commands are generic VRAM operations:
write words, fill, copy within VRAM, and read back. Reads (`pf8g_pget`,
`pf8g_sget`, `pf8g_mget`, `pf8g_fget`) wait for the queue to drain, then read
VRAM through a read-back port.

### Pipeline

```
FIFO → decoder → primitive units ─┐
                 (line, span/rect,├─▶ pixel stage → VRAM (screen)
                  circle/oval,    │   camera · clip · draw palette ·
                  sprite/sspr,    │   transparency · fill pattern ·
                  map, tline,     │   bitplane mask · secondary palette
                  glyph/print)  ──┘
```

- All primitive units emit a common pixel stream so the pixel stage is shared.
- Throughput target: 1 pixel/clock. A full 128×128 screen is 16 K pixels,
  about 160 µs at 100 MHz, so units can be simple and serial.
- `pf8g_flip()` queues a FLIP command: the GPU copies the screen region
  (8 KB at the current screen base) into a display buffer that scanout owns,
  then signals the frame as done.

### Display buffer and sinks

The GPU's output ends at the **display buffer**: 128×128 colour indices plus
that frame's display state (screen palette, per-scanline palette selection,
screen mode). The GPU always writes it the same way; interchangeable sinks
read it, so the GPU never knows how its frames are consumed:

| Sink | Used for |
|---|---|
| Simulation dump | Verilator test bench writes each frame to a PNG, compared pixel-for-pixel with the C reference model |
| Frame capture | On hardware, copies frames into DDR so the PS can read them back for the same comparison |
| Live scanout | Video output (below) |

### Video output — live scanout to DisplayPort/HDMI

On the KV260 the HDMI connector is not wired to the PL. Video for both DP
and HDMI comes from the PS DisplayPort controller, and the carrier card
splits it into DP and HDMI 1.4 outputs. The DP controller accepts **live
video from the PL**, so:

- A SystemVerilog scanout block generates video timing for **1280×720 @ 60 Hz**
  (74.25 MHz pixel clock), reads the display buffer, applies the screen
  palette (including extended colours 128–143), per-scanline palette and
  screen mode, and scales each pixel 5×5 into a centred 640×640 image with
  black borders.
- It streams pixels and sync to the DP controller's live video input. No DDR
  traffic; latency is a fraction of a frame.
- The PS configures the DP controller once at boot.
- The palette/scaling logic is shared with a simulation model so it is
  tested before reaching the board.

## Sound unit — Proposed

- Owns its own SFX/music memory (64 SFX + 64 music patterns, PICO-8 format);
  written by the SDK through the sound unit's command interface.
- 4 channels; each runs an SFX player that reads 32-note SFX from that memory.
- Notes: pitch (0–63), waveform (0–7, or custom instrument from SFX 0–7),
  volume (0–7), effect (0–7: none, slide, vibrato, drop, fade in, fade out,
  fast arpeggio, slow arpeggio).
- Per-SFX speed, loop points, and 0.2.x filters (noise, buzz, detune,
  reverb, dampen).
- A music sequencer walks 64 patterns with loop/stop flags and fades.
- PCM streaming path for sample playback.
- CPU interface: command registers for `pf8s_sfx()` and `pf8s_music()`, status
  registers for current SFX/note per channel and music pattern.
- Output: a mono sample stream at 22 050 Hz.

### Audio output — over HDMI/DP

The sound unit only produces samples; interchangeable sinks consume them,
mirroring the display sinks: a WAV file in simulation, capture to DDR on
hardware, and live output.

Live output goes through the same PS DisplayPort controller as video. It
accepts **live audio from the PL** over AXI4-Stream (2 channels, 24-bit,
44.1 or 48 kHz). The audio path:

1. Upsample 22 050 Hz → **44 100 Hz** (exactly 2×; interpolate rather than
   repeat samples to reduce imaging).
2. Duplicate mono to both channels, widen to 24 bits.
3. Stream to the DP controller's live audio input.

To verify on hardware:

- Whether the carrier card's DP/HDMI splitter (STDP4320) passes DP audio
  through to HDMI. DP output should carry it either way.
- Live audio/video input is documented by AMD's bare-metal DP driver; the
  Linux driver lists live input as experimental. See *PS software* for the
  plan.

Fallback if HDMI audio fails: a Digilent Pmod I2S2 DAC on the Pmod header,
driven by an I2S transmitter in the PL. AMD's own KV260 reference design
uses this route, and it reuses the same sample stream.

## PS software — Linux

The PS runs Linux (Kria Ubuntu or PetaLinux) from the start, because it makes
development much easier: USB keyboards and gamepads through the standard input stack, carts
and save data as ordinary files, networking for copying builds to the board
and SSH, runtime loading of PL designs, and scripts for hardware tests (frame
and audio capture).

PS-side programs:

- **Console daemon:** loads the PL design, loads a cart (code into program
  RAM, file into the cart buffer), releases the RISC-V core, forwards
  keyboard (later gamepad) state to the input registers, writes save data back, prints `pf8_printh`
  output.
- **DP live setup:** configures the DisplayPort controller for live video and
  audio from the PL. Research R5 found the switch is two registers. The first
  approach is to let Linux set up the display mode as usual, then switch
  those registers to the live input. Next come the newer Linux driver's
  live-input support, and configuring the controller entirely from a
  user-space program following AMD's bare-metal driver. Sending frames
  through DDR memory is a last resort
  ([R5](research/r5-dp-live-video.md)).
- **Test tools:** read back captured frames and audio for comparison with the
  C reference model.

PL access from user space goes through UIO (the board's kernel is already
set up for it) or `/dev/mem` mappings. Designs are built with Vivado 2026.x
from Tcl scripts and loaded at run time with `xmutil`
([R4](research/r4-kv260-workflow.md)).

Moving work into the PL later is a separate milestone; candidates include
input (e.g. wired controllers read directly by the PL) and cart loading.

## RISC-V core — Proposed

- **CV32E40P** (OpenHW), configured as **RV32IMF**, with tightly-coupled
  program RAM. The F extension gives hardware single-precision float.
  Chosen in research R3 ([r3-riscv-core.md](research/r3-riscv-core.md)),
  which ran C programs on it in Verilator.
- Bare metal, no OS. Program RAM in URAM/BRAM, loaded by the PS while the core
  is held in reset.
- Memory map (draft): program RAM at `0x0000_0000`, read-only cart buffer, GPU FIFO/status, sound
  unit, input and timer registers in an MMIO window at `0x1000_0000`.

## C SDK — Proposed

- Toolchain: xPack `riscv-none-elf-gcc` (pinned),
  `-march=rv32imf_zicsr -mabi=ilp32f -ffp-contract=off`.
- Game code is also compiled for the desktop runtime, and both builds must
  compute identical floats: both use `-ffp-contract=off`, and the SDK supplies
  its own math functions (`pf8_sin` etc.) instead of each platform's library.
- The runtime owns `main()`. It calls user callbacks:
  `pf8_init()`, `pf8_update()` (60 Hz), `pf8_draw()`, and ends each
  frame with an implicit `pf8g_flip()` plus vsync wait.
- Three API layers, one prefix each: `pf8g_` (GPU, e.g. `pf8g_spr`),
  `pf8s_` (sound, e.g. `pf8s_sfx`), and `pf8_` for the rest of the SDK
  (e.g. `pf8_btn`, `pf8_peek`). `<pf8.h>` includes all three.
- Math helpers matching PICO-8 conventions where useful
  (`pf8_mid`, `pf8_sgn`, `pf8_rnd`); trig is standard (radians, normal sign).
- Calls with more than six parameters take a descriptor struct.
- API references: [gpu-api.md](gpu-api.md), [sound-api.md](sound-api.md),
  [api.md](api.md).

## Cart format (`.pf8`) — Proposed

Little-endian container produced by a host tool from an ELF plus asset files.
Version 1, the exact form of this sketch, is defined in
[milestone3.md, 4.7](planning/milestone3.md#47-the-cart-format) and was built
in M3 P4 ([console-hardware.md, 7.1](console-hardware.md#71-the-pf8-cart)).

```
header (32 bytes)
  magic        "PF8\0"
  version      u16
  flags        u16      (e.g. 60 fps)
  entry        u32      RISC-V entry point
  section_cnt  u32
  crc32        u32      over everything after the header
  reserved
section table: { type u32, load_addr u32, size u32, offset u32 } × section_cnt
section data
```

Section types:

| Type | Contents | Placed by |
|---|---|---|
| `CODE` | Flat RV32 binary (`.text`, `.rodata`, `.data`) | PS → program RAM |
| `BSS` | Size only | PS zeroes it |
| `GFX` | Sprite sheet | SDK → GPU VRAM |
| `MAP` | Map cells | SDK → GPU VRAM |
| `FLAGS` | Sprite flags | SDK → GPU VRAM |
| `FONT` | Custom font (optional) | SDK → GPU VRAM |
| `MUSIC` | Music patterns | SDK → sound unit |
| `SFX` | Sound effects | SDK → sound unit |
| `EXTRA` | Data for a PICO-8-style address (e.g. extended memory) | SDK, routed by address |
| `META` | Title, author, label image | not loaded |

The PS loader validates the header and CRC, copies `CODE` to program RAM,
zeroes `BSS`, copies the whole `.pf8` into a read-only cart buffer in the
RISC-V address space, then releases the core from reset at `entry`. Before
calling `pf8_init`, the SDK runtime walks the section table and uploads the
asset sections with ordinary GPU and sound commands; `pf8_reload` repeats this
for a range. Neither the PS loader nor the GPU interprets asset data.

Host tools convert PNG sprite sheets and map/SFX sources into sections; they
can also lift the graphics, map and SFX sections from `.p8` files (ignoring
their Lua code).

## Verification — Proposed

- A **C reference model** of the GPU and sound unit, sharing the command
  encoder with the SDK. It runs inside the **desktop runtime**, which lets
  games be developed without hardware on Linux and macOS: a GLFW 3.4 window
  drawn with WebGPU (wgpu-native), built with CMake the same way as the
  [scriblz](https://codeberg.org/scriblz/scriblz) project.
- The desktop runtime can record a run's input (buttons per frame), every
  GPU command word, and every frame. Runs are fully set by their input:
  time comes from the frame count and random numbers from a recorded seed.
- Calyx output is simulated with Verilator. The recorded commands (GPU only)
  or inputs (whole console) are replayed, and frames and audio samples are
  compared exactly with the reference model.
- The same recordings are replayed on the board.

## Milestones

Replaced by the plan: [planning/overview.md](planning/overview.md). The
first version builds, in order: the game on the desktop, the GPU subset in
simulation, the whole console in simulation, video on the board, the game
on the board, and sound. Features the game does not need (the full graphics
API, 0.2.x features, gamepads, moving PS work into the PL) come in later
milestones.

## Open questions

- Does the STDP4320 splitter pass audio to HDMI? Researched in R9, before
  the sound milestone.
- Program RAM size (URAM budget vs. typical game size); measured in M3
  ([R3-I3](research/r3-riscv-core.md#8-not-yet-answered)).
- Exact command encodings; the ones the first game needs are fixed in M1
  ([milestone1.md](planning/milestone1.md)), the rest when the features are
  added.
