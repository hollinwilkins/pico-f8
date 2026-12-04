# pico-f8 architecture

Status: draft. This records the decisions made so far and proposes the
designs that follow from them. Sections marked **Proposed** still need review.

## Goal

A hardware fantasy console with the capabilities of PICO-8 (including the
0.2.x additions), running on an AMD Kria KV260:

- Games are written in **C** (no Lua anywhere) against the `pf8_` API.
- Game code runs on a **RISC-V softcore** in the programmable logic (PL).
- Drawing is done by a **custom graphics processor written in Calyx**
  (via the calyx-py builder). The CPU drives it with an immediate-mode
  command queue.
- Sound is produced by a **hardware sound unit** with PICO-8's SFX/music model.
- The ARM cores (PS) act as the **system controller**: boot, cart loading,
  display setup and gamepad input. Later we revisit moving these into the PL.

Non-goals: running `.p8` carts or Lua code; copying PICO-8's proprietary
assets (boot screen, editors, runtime).

## Decisions

| Topic | Decision |
|---|---|
| Game language | C only |
| API prefix | `pf8_` for every public symbol, macro and type |
| Numbers | `float` (hardware single precision) replaces PICO-8's 16.16 fixed point; no fixed-point type. Integers wherever they fit naturally (colours, sprite/SFX indices, flags, bitfields, sizes) |
| CPU ↔ GPU | Direct MMIO writes into a hardware command FIFO (CPU stalls when full) |
| Cart file | Custom `.pf8` container with assets and RISC-V machine code |
| PS role | Boot, cart loading, display setup, gamepads (revisit later) |
| Feature level | PICO-8 including 0.2.x additions |
| GPU language | Calyx, generated with calyx-py |

## System overview

```
                 ┌──────────────── PS (ARM Cortex-A53) ────────────────┐
                 │ boot · PL bitstream · cart loader · DP setup · USB  │
                 │ gamepads → input regs · reset/release of RISC-V     │
                 └───────┬──────────────────────────┬──────────────────┘
                         │ AXI (control, loading)   │ DP live video/audio
 ┌───────────────────────┼─────────── PL ───────────┼──────────────────┐
 │                       ▼                          │                  │
 │  ┌──────────────┐   cmd FIFO   ┌──────────────┐  │  ┌────────────┐  │
 │  │ RISC-V core  │─────────────▶│ GPU (Calyx)  │──┼─▶│ scanout +  │  │
 │  │ RV32IMF      │◀── sync/rd ──│              │  │  │ upscale    │  │
 │  │ program RAM  │              └──────┬───────┘  │  │ (SV)       │  │
 │  └──────┬───────┘                     │          │  └────────────┘  │
 │         │ regs                 ┌──────▼───────┐  │                  │
 │         ├─────────────────────▶│ console RAM  │◀─┼── cart loader    │
 │         │                      │ 64 KB        │  │                  │
 │         ▼                      └──────▲───────┘  │                  │
 │  ┌──────────────┐                     │          │                  │
 │  │ sound unit   │─────────────────────┘ sfx/music data   audio ─────┘
 │  └──────────────┘                                                   │
 └─────────────────────────────────────────────────────────────────────┘
```

### Partitioning between Calyx and SystemVerilog

Calyx assumes one clock domain and has no first-class bus interfaces, so:

- **Calyx:** GPU command decoder, primitive units, pixel pipeline; likely the
  sound unit's sequencer and voices too.
- **SystemVerilog:** MMIO/AXI bridges, the command FIFO's CPU-facing side,
  video timing, scanout and upscaling, clock-domain crossings, top level.

## Console RAM — Proposed

A 64 KB on-chip memory with the PICO-8 0.2.x layout. Keeping the familiar
layout gives the 0.2.x remapping features (screen/sprite/map base registers)
a natural home and lets the sound unit read SFX/music data in place.

| Range | Contents |
|---|---|
| `0x0000–0x0FFF` | Sprite sheet (upper half) |
| `0x1000–0x1FFF` | Sprite sheet (lower half) / map rows 32–63 (shared) |
| `0x2000–0x2FFF` | Map rows 0–31 |
| `0x3000–0x30FF` | Sprite flags |
| `0x3100–0x31FF` | Music patterns |
| `0x3200–0x42FF` | SFX |
| `0x4300–0x55FF` | General use |
| `0x5600–0x5DFF` | Custom font |
| `0x5E00–0x5EFF` | Persistent cart data |
| `0x5F00–0x5F7F` | Draw state / hardware state |
| `0x5F80–0x5FFF` | GPIO |
| `0x6000–0x7FFF` | Screen (4 bpp, 128×128) |
| `0x8000–0xFFFF` | Extended memory (0.2.x) |

Ownership: the GPU and sound unit read and write it directly. The CPU reaches
it only through `pf8_peek*`/`pf8_poke*`/`pf8_memcpy`/`pf8_memset` and asset
upload calls; each of these first waits for the command queue to drain, so CPU
accesses are always ordered after the draws queued before them.

Draw state at `0x5F00–0x5F7F` (palettes, camera, clip, fill pattern, colour,
screen mode, remap bases) is mirrored in GPU registers. Commands update both;
a CPU poke into this range goes through the GPU so the registers stay in sync.

## Graphics processor — Proposed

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

A status register exposes FIFO free space and an idle flag; `pf8_sync()`
spins until the GPU is idle. Reads (`pf8_pget`, `pf8_sget`, `pf8_mget`,
`pf8_fget`) sync and then read console RAM.

### Pipeline

```
FIFO → decoder → primitive units ─┐
                 (line, span/rect,├─▶ pixel stage → console RAM (screen)
                  circle/oval,    │   camera · clip · draw palette ·
                  sprite/sspr,    │   transparency · fill pattern ·
                  map, tline,     │   bitplane mask · secondary palette
                  glyph/print)  ──┘
```

- All primitive units emit a common pixel stream so the pixel stage is shared.
- Throughput target: 1 pixel/clock. A full 128×128 screen is 16 K pixels,
  about 160 µs at 100 MHz, so units can be simple and serial.
- `pf8_flip()` queues a FLIP command: the GPU copies the screen region
  (8 KB at the current screen base) into a display buffer that scanout owns,
  then signals the frame as done.

### Scanout

Reads the display buffer, applies the screen palette (`0x5F10`) and the
per-scanline palette selection (`0x5F70`), handles screen modes
(`0x5F2C`: stretch, mirror, flip), and upscales 128×128 to the output mode.
The 16 extended colours (128–143) live here.

## Sound unit — Proposed

- 4 channels; each runs an SFX player that reads 32-note SFX from console RAM.
- Notes: pitch (0–63), waveform (0–7, or custom instrument from SFX 0–7),
  volume (0–7), effect (0–7: none, slide, vibrato, drop, fade in, fade out,
  fast arpeggio, slow arpeggio).
- Per-SFX speed, loop points, and 0.2.x filters (noise, buzz, detune,
  reverb, dampen).
- A music sequencer walks 64 patterns with loop/stop flags and fades.
- PCM streaming path for sample playback.
- CPU interface: command registers for `pf8_sfx()` and `pf8_music()`, status
  registers for `pf8_stat()` queries (current SFX/note per channel, pattern).
- Output: 22 050 Hz, routed to DisplayPort audio or a Pmod DAC (TBD).

## RISC-V core — Proposed

- **VexRiscv/VexiiRiscv, RV32IMF** with instruction/data caches or
  tightly-coupled RAM. The F extension gives hardware single-precision float.
- Bare metal, no OS. Program RAM in URAM/BRAM, loaded by the PS while the core
  is held in reset.
- Memory map (draft): program RAM at `0x0000_0000`, GPU FIFO/status, sound
  unit, input and timer registers in an MMIO window at `0x1000_0000`.

## C SDK — Proposed

- Toolchain: `riscv32-unknown-elf-gcc -march=rv32imf -mabi=ilp32f`.
- The runtime owns `main()`. It calls user callbacks:
  `pf8_init()`, `pf8_update()` (30 or 60 Hz), `pf8_draw()`, and ends each
  frame with an implicit `pf8_flip()` plus vsync wait.
- Every public symbol uses the `pf8_` prefix (e.g. `pf8_cls`, `pf8_spr`,
  `pf8_map`, `pf8_print`, `pf8_sfx`, `pf8_btn`).
- Math helpers matching PICO-8 conventions where useful
  (`pf8_sin`/`pf8_cos` with turns rather than radians, `pf8_atan2`, `pf8_rnd`).
- A full API reference is a separate document, to be written and reviewed
  before implementation (`docs/api.md`).

## Cart format (`.pf8`) — Proposed

Little-endian container produced by a host tool from an ELF plus asset files.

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

| Type | Destination |
|---|---|
| `CODE` | RISC-V program RAM (flat binary; `.text`, `.rodata`, `.data`) |
| `BSS` | Size only; zeroed by the loader |
| `GFX` | Console RAM `0x0000` |
| `MAP` | Console RAM `0x2000` |
| `FLAGS` | Console RAM `0x3000` |
| `MUSIC` | Console RAM `0x3100` |
| `SFX` | Console RAM `0x3200` |
| `FONT` | Console RAM `0x5600` (optional) |
| `EXTRA` | Any console RAM address (e.g. extended memory) |
| `META` | Title, author, label image; not loaded |

The PS loader validates the header and CRC, copies each section to its
destination over AXI, zeroes BSS, then releases the RISC-V core from reset at
`entry`. Host tools convert PNG sprite sheets and map/SFX sources into
sections; they can also lift the graphics, map and SFX sections from `.p8`
files (ignoring their Lua code).

## Verification — Proposed

- A **C reference model** of the GPU and sound unit, sharing the command
  encoder with the SDK. It doubles as a desktop runtime for developing games
  without hardware.
- Calyx output simulated with Verilator; framebuffers and audio samples are
  compared against the reference model for every test program.

## Milestones — Proposed

1. Toolchain and simulation setup (calyx-py, Calyx compiler, Verilator).
2. GPU skeleton in sim: FIFO, decoder, `cls`/`pset`/`rectfill`, checked
   against the C model.
3. On-board video: scanout + DP via the PS, showing a GPU-drawn frame.
4. RISC-V core + minimal SDK + direct-write command path.
5. Full graphics API, including 0.2.x features.
6. Sound unit.
7. `.pf8` format, host tools, PS cart loader, gamepads.
8. Revisit PS responsibilities and move what we can into the PL.

## Open questions

- Confirm KV260 video/audio routing (DP through the PS; HDMI availability).
- Program RAM size (URAM budget vs. typical game size).
- Exact command encodings; to be fixed alongside `docs/api.md`.
- Frame rate selection and how `pf8_update` timing is driven.
