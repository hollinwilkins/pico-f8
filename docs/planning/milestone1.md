# Milestone 1: the game on the desktop

Status: built on branch `m1-desktop`; waiting for the owner's review. All
eight phases are done ([section 3](#3-phases)); the macOS build is untested
([M1-Q2](#m1-q2-macos-build)). Everything below is *from Claude, tentative*
unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases](#3-phases)
  - [3.1 P1: repository and tools](#31-p1-repository-and-tools)
  - [3.2 P2: SDK headers and command encoding](#32-p2-sdk-headers-and-command-encoding)
  - [3.3 P3: GPU reference model](#33-p3-gpu-reference-model)
  - [3.4 P4: desktop runtime](#34-p4-desktop-runtime)
  - [3.5 P5: asset pipeline](#35-p5-asset-pipeline)
  - [3.6 P6: the game](#36-p6-the-game)
  - [3.7 P7: tests and replay](#37-p7-tests-and-replay)
  - [3.8 P8: simulation harness smoke test](#38-p8-simulation-harness-smoke-test)
- [4. Design](#4-design)
  - [4.1 How one frame flows](#41-how-one-frame-flows)
  - [4.2 GPU commands for this milestone](#42-gpu-commands-for-this-milestone)
  - [4.3 Determinism](#43-determinism)
  - [4.4 Recording files](#44-recording-files)
  - [4.5 The game](#45-the-game)
  - [4.6 Asset sources](#46-asset-sources)
  - [4.7 Desktop build setup](#47-desktop-build-setup)
- [5. Investigations](#5-investigations)
- [6. Open questions](#6-open-questions)
- [Appendix A. API used by the game](#appendix-a-api-used-by-the-game)

## 1. Goal

*From user:* build the tools, the simulation harness, the C reference model
and desktop runtime, and the game, running on the desktop without sound.

Done when:

1. The game is playable in a desktop window with the keyboard at 60 fps.
2. A recorded play-through replays to identical frames, every time.
3. Reference-model tests pass for every GPU command the game uses.
4. A trivial Calyx design runs in Verilator through the same frame-compare
   tool (ready for M2).

## 2. Decisions this milestone starts from

From the overview's [decisions](overview.md#4-decisions-this-plan-starts-from),
the ones that shape M1:

- *From user:* C only; 60 fps; keyboard only; no sound until M6.
- *From user:* the game is the hedgehog road-crossing game in
  [4.5](#45-the-game).
- *From user:* the desktop runtime runs on both linux-dev and the owner's
  MacBook. It uses GLFW 3 and WebGPU, set up the same way as the owner's
  [scriblz](https://codeberg.org/scriblz/scriblz) project
  ([4.7](#47-desktop-build-setup)).
- *From user:* game art is PNG images drawn by Claude; the map is a text
  grid that the asset tool also renders as an image
  ([4.6](#46-asset-sources)).
- *From user:* a browser build comes later, as its own milestone.
- *From user:* exact PICO-8 matching does not matter; the behaviour choices
  R1-U1 to R1-U8 in
  [R1 section 9](../research/r1-pico8-behaviour.md#9-behaviour-the-manual-leaves-unspecified)
  are accepted.
- *From research:* PICO-8's palette and font are CC-0 and may be used
  ([R1 section 3](../research/r1-pico8-behaviour.md#3-what-we-may-reuse)).
- *From user:* Calyx and Filament come in as git submodules; the RISC-V
  compiler is a pinned xPack download. M1 only needs Calyx (for P8).
- The architecture draft's API docs ([gpu-api.md](../gpu-api.md),
  [api.md](../api.md)) define the calls; M1 implements only the subset in
  [Appendix A](#appendix-a-api-used-by-the-game).

## 3. Phases

In order. Each phase ends with something runnable.

| Phase | Status | Where |
|---|---|---|
| P1 repository and tools | Done | `CMakeLists.txt`, `CMakePresets.json`, `cmake/`, `scripts/setup.sh`, `third_party/` |
| P2 SDK and command encoding | Done | `sdk/`; encoding in [gpu-api.md](../gpu-api.md#command-encoding-first-version-subset) |
| P3 GPU reference model | Done | `refmodel/` |
| P4 desktop runtime | Done on Linux; macOS untested | `desktop/` |
| P5 asset pipeline | Done | `tools/pf8asset.c`, `game/assets/` |
| P6 the game | Done | `game/src/main.c` |
| P7 tests and replay | Done: 3 tests | `tests/` |
| P8 simulation smoke test | Done: 1 test | `hw/sim/` |

### 3.1 P1: repository and tools

- Create the folders from the overview's
  [repository layout](overview.md#52-repository-layout) that M1 uses.
- Add Calyx as a submodule under `third_party/` and a setup script that
  builds it and fetches xPack GCC (xPack is not used until M3 but is
  checked now).
- CMake with presets (`debug`, `release`) and the Ninja generator builds
  everything and runs the tests (`cmake --workflow` or `ctest`), as in
  scriblz ([4.7](#47-desktop-build-setup)).
- **Needs the owner:** run `sudo apt install ninja-build` on linux-dev,
  since Claude has no sudo there. On the MacBook: Xcode command-line tools,
  CMake and Ninja (for example from Homebrew).

### 3.2 P2: SDK headers and command encoding

- `sdk/include/pf8.h` and `pf8g.h` declare the calls in
  [Appendix A](#appendix-a-api-used-by-the-game), with the signatures in
  the API docs.
- The SDK's GPU calls do nothing but pack command words
  ([4.2](#42-gpu-commands-for-this-milestone)) and hand them to a
  "send word" function. On the desktop that function calls the reference
  model; on RISC-V (M3) it writes the hardware FIFO. The packing code is
  the same file in both builds.
- The SDK's own `pf8_` code (`btnp` key repeat, `rnd`, `time`, `print`'s
  string walking) is plain C shared by both builds.
- The command encodings chosen here are written into
  [gpu-api.md](../gpu-api.md).

### 3.3 P3: GPU reference model

- `refmodel/` takes command words in and keeps the GPU's state: 64 KB of
  VRAM, draw state, and the display buffer.
- It draws exactly as the hardware will, following the rules in
  [R1 sections 5–7](../research/r1-pico8-behaviour.md#5-memory-layout)
  and R1-U1 to R1-U8.
- It is written to be easy to read and to compare against, not to be fast.

### 3.4 P4: desktop runtime

- `desktop/` owns `main()`: it opens a 640×640 GLFW window (128×128 at
  5×), calls `pf8_init`, then `pf8_update` and `pf8_draw` 60 times a
  second.
- Each frame, the display buffer's colour indices are uploaded to a small
  WebGPU texture, and a WGSL shader looks up the palette and draws it
  scaled with no smoothing. This is the same job the scanout block does in
  hardware (M4).
- Keyboard mapping is PICO-8's player 0
  ([R1 Appendix B](../research/r1-pico8-behaviour.md#appendix-b-keyboard-mapping)).
- Options to save the input log, the command trace and the frames, to
  replay an input log instead of reading the keyboard, and to run with no
  window ([4.4](#44-recording-files)).

### 3.5 P5: asset pipeline

- A host tool in `tools/` reads the game's PNG and text asset sources
  with libpng ([4.6](#46-asset-sources)) and turns them into sprite sheet,
  map and flag data. It rejects any colour that is not in the palette.
- The SDK uploads that data into VRAM at startup with ordinary
  `vram_write` commands, as the architecture draft describes for carts.
  In M1 the data is linked into the program; the `.pf8` cart file arrives
  in M3.
- The default font is converted once from the CC-0 font image and uploaded
  the same way.

### 3.6 P6: the game

Write the game proposed in [4.5](#45-the-game) in `game/`, using only the
[Appendix A](#appendix-a-api-used-by-the-game) calls.

### 3.7 P7: tests and replay

- One small test per GPU command: draws into the reference model and
  compares with a checked-in expected image, including the edge cases
  R1-U1 to R1-U8.
- A recorded play-through of the game (input log plus a hash of every
  frame) is checked in; the test run replays it and fails on any changed
  frame, saving a PNG of the first difference.

### 3.8 P8: simulation harness smoke test

- `hw/sim/` holds a Verilator test bench for a tiny Calyx design that
  clears a 128×128 buffer to one colour, generated with calyx-py.
- Its output goes through the same frame-compare tool as P7.
- This proves the Calyx → Verilator → compare path before M2 depends on it.

## 4. Design

### 4.1 How one frame flows

![The game calls the SDK, which encodes commands for the reference model, which flips frames to the display buffer and window](img/m1-desktop-frame.svg)

1. The runtime reads the keyboard (or the input log) into button state.
2. The game's `pf8_update` and `pf8_draw` call the SDK.
3. Each GPU call becomes command words, which the reference model runs at
   once.
4. After `pf8_draw`, the runtime sends a flip. The reference model copies
   the screen into the display buffer, which the window shows.
5. Dashed paths save the command words and frames when recording.

### 4.2 GPU commands for this milestone

Every command is a header word followed by argument words, as in the
architecture draft's
[command interface](../architecture.md#command-interface):
`[31:24]` opcode, `[23:16]` argument word count, `[15:0]` flags.
Coordinates are signed 16-bit, packed two per word.

| Command | Arguments | Used by |
|---|---|---|
| `RESET` | — | startup |
| `CLS` | colour | `pf8g_cls` |
| `RECT`, `RECTFILL` | two corners, colour | `pf8g_rect`, `pf8g_rectfill` |
| `SPR` | sprite number, position, size, flip flags | `pf8g_spr` |
| `MAP` | map cell, screen position, size, layer mask | `pf8g_map` |
| `GLYPH` | character, position, colour | `pf8g_print` (one per character) |
| `CAMERA` | offset | `pf8g_camera` |
| `COLOR` | colour | `pf8g_color` |
| `PAL` | from, to, which palette | `pf8g_pal`, `pf8g_pal_reset` |
| `PALT` | 16-bit mask | `pf8g_palt`, `pf8g_palt_mask` |
| `VRAM_WRITE` | address, length, data words | asset upload |
| `VRAM_READ` | address, length | `pf8g_mget`, `pf8g_fget` |
| `FLIP` | — | end of frame |

Opcode numbers are chosen in [P2](#32-p2-sdk-headers-and-command-encoding).
`VRAM_READ` returns data through a read-back path; on the desktop that is a
function call, in hardware it is a register (designed in M2).

### 4.3 Determinism

Replays and every later comparison depend on a run being fully set by its
input log:

- `pf8_time()` is the frame count divided by 60, not the wall clock.
- `pf8_rnd` uses a fixed seed stored in the input log's header.
- The game reads no other outside state.
- Both builds use `-ffp-contract=off` and the SDK's own math functions
  ([R3 section 6](../research/r3-riscv-core.md#6-matching-the-c-reference-model-bit-for-bit)).

### 4.4 Recording files

| File | Contents |
|---|---|
| Input log | Small header (format version, random seed), then one byte per frame: player 0's six button bits |
| Command trace | Every command word in order, 32-bit little-endian; `FLIP` marks each frame's end |
| Frames | 128×128 colour indices per frame (16 KB); a tool converts any frame to PNG |

Checked-in replay tests store a hash per frame instead of the frames.

### 4.5 The game

*From user:* the game as proposed below. Its name is still to be chosen.
A hedgehog crosses busy roads to get home.

- One 128×128 screen made of 8×8 tiles: a pavement at the bottom, two
  groups of road lanes split by a grass verge, and a hedge with the
  hedgehog's home at the top.
- Each lane has vehicles of one kind (cars, vans, bikes) moving at its own
  speed and direction, wrapping around the screen edges.
- The hedgehog moves one tile per press (`btnp`), with a short hop
  animation and facing flips.
- Reaching home scores points and starts the next round with faster
  traffic. Being hit loses one of three lives.
- A title screen, a score and lives line, and a game-over screen with the
  best score of the session.

### 4.6 Asset sources

*From user:* art is PNG images, drawn by Claude. Claude writes them with a
script, so they can still be edited in any paint program afterwards.

- **Sprites:** one 128×128 PNG sprite sheet, using only the 16 palette
  colours ([R1 Appendix A](../research/r1-pico8-behaviour.md#appendix-a-palette)),
  in the layout PICO-8 uses (sprite `n` at column `n % 16`, row `n / 16`).
- **Map:** *from user:* a text grid, one character per tile, with a legend
  mapping characters to sprite numbers. The asset tool also renders the map
  as a PNG with the real sprites, so it can be reviewed as a picture.
- **Flags:** a short text file listing each sprite's flags (for example
  "solid", "road").

### 4.7 Desktop build setup

*From user:* set up the same way as
[scriblz](https://codeberg.org/scriblz/scriblz) (read at commit `6a7d775`):

| Part | How scriblz does it | In pico-f8 |
|---|---|---|
| Build | CMake ≥ 3.27, `CMakePresets.json` with `debug` and `release` presets, Ninja generator, a `build-<preset>` folder each | Same |
| WebGPU | wgpu-native **v29.0.1.1** prebuilt static library, downloaded by `FetchContent` for the platform (`linux-x86_64`, `macos-aarch64`, …); release or debug build | Same, version pinned |
| GLFW | **3.4** from its git repository by `FetchContent`, built from source, examples, tests and docs off; `GLFW_INCLUDE_NONE` | Same |
| Window surface | `hw_gutil.h` (the owner's single-header library, Zlib licence) creates a WebGPU surface from the GLFW window | Copy `hw_gutil.h` into `third_party/`, pinned to scriblz `6a7d775` |
| PNG | libpng **v1.6.58** by `FetchContent`, static | Same, for the asset tool and frame PNGs |
| macOS | Compiles the file that creates the surface as Objective-C and defines `GLFW_EXPOSE_NATIVE_COCOA`; links Metal and QuartzCore | Same |
| Linux | No native-window define is set in scriblz, so surface creation has no Linux case there | Define `GLFW_EXPOSE_NATIVE_X11` and `GLFW_EXPOSE_NATIVE_WAYLAND` so both Linux window systems work |
| Browser | Extra presets build with Emscripten and Dawn | *From user:* later, as its own milestone |

*From Claude, tentative:* because the desktop runtime is CMake-based, the
whole project uses CMake, including the Calyx and Verilator steps
([P8](#38-p8-simulation-harness-smoke-test)).

## 5. Investigations

### M1-I1: Work per frame

Measure the game's GPU work per frame from its command trace: commands,
pixels drawn, VRAM bytes written. This sets M2's speed target against the
60 fps budget.

**Result** (measured 2026-12-19 with `tools/pf8trace` on the recorded
play-through, 947 frames):

| Per frame | Average | Maximum |
|---|---|---|
| Command words | 177 | 256 |
| Commands | 87 | 113 |
| Pixels visited by drawing loops | 19 032 | 23 242 |
| Pixels written | 18 054 | 22 431 |
| VRAM bytes written (the clear) | 8 192 | 8 192 |

Most commands are `PAL` (40, recolouring vehicles), `SPR` (24) and `GLYPH`
(18). Most pixels come from the one `MAP` call (16 × 16 cells = 16 384
pixels).

*From Claude:* at an assumed 100 MHz GPU clock a 60 fps frame has about
1.67 million cycles. Clearing (16 384 pixels) plus drawing (about 23 000
pixels at most) at R2's measured 2–3 cycles per pixel is at most about
120 000 cycles, roughly 7% of the frame. M2 can use simple serial loops.

## 6. Open questions

Raised while building; to settle at the M1 review.

### M1-Q1: Rules settled while building

Building M1 needed some rules no document had fixed. They are listed in
[gpu-api.md](../gpu-api.md#command-encoding-first-version-subset): a colour
given to any command becomes the current colour; character codes 0–15 are
not drawn; the map is 128 × 32 cells; text is written in lower case to get
capitals. Do you accept them? *From Claude, tentative: yes.*

### M1-Q2: macOS build

The build is set up for macOS the same way as scriblz, but Claude cannot
reach the MacBook, so it is untested. Can you run the build steps in the
[README](../../README.md#building) there and report what happens? *Open.*

### M1-Q3: Playing the game

The window was checked on a virtual display; nobody has played the game
with a keyboard yet. linux-dev has no logged-in desktop, so play it on the
MacBook (or log in on linux-dev) and say what to change: speed, difficulty,
art, text. *Open.*

## Appendix A. API used by the game

From R1's
[candidate subset](../research/r1-pico8-behaviour.md#10-candidate-api-subset-for-the-first-version);
the game may trim it further.

| Area | Calls |
|---|---|
| Frame loop | `pf8_init`, `pf8_update`, `pf8_draw` (runtime flips after draw) |
| Screen | `pf8g_cls`, `pf8g_rect`, `pf8g_rectfill` |
| Sprites and map | `pf8g_spr`, `pf8g_map`, `pf8g_mget`, `pf8g_fget` |
| Text | `pf8g_print` with the default font |
| Draw state | `pf8g_camera`, `pf8g_color`, `pf8g_pal`, `pf8g_pal_reset`, `pf8g_palt` |
| Input | `pf8_btn`, `pf8_btnp` (player 0) |
| Other | `pf8_rnd`, `pf8_rnd_int`, `pf8_srand`, `pf8_time` |

Not in M1: lines, circles, ovals, `sspr`, `tline`, fill patterns, clip, the
extra colours, screen modes and other 0.2.x display features, the
PICO-8-style address map (`pf8_peek`/`pf8_poke`), save data.
