# R1: PICO-8 behaviour for the first version

Status: research complete. Feeds milestone M1 (tools, C reference model, and
the game on the desktop), and through M1 every later milestone, because the
reference model defines what "correct" means for the hardware.

**Provenance and status labels used in this document**

- *Manual*: stated in the official PICO-8 manual (v0.2.7).
- *Other source*: stated by a source other than the manual; named each time.
- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude during research; not decided until the
  user agrees.
- *Assumed* / *tentative* / *open*: we are proceeding on it but might change
  our minds / a leaning, not yet agreed / not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. What we may reuse](#3-what-we-may-reuse)
- [4. Program structure and timing](#4-program-structure-and-timing)
- [5. Memory layout](#5-memory-layout)
  - [5.1 Address map](#51-address-map)
  - [5.2 Pixels, sprites, map and flags](#52-pixels-sprites-map-and-flags)
- [6. Draw state](#6-draw-state)
- [7. Drawing functions](#7-drawing-functions)
  - [7.1 cls](#71-cls)
  - [7.2 rect and rectfill](#72-rect-and-rectfill)
  - [7.3 spr](#73-spr)
  - [7.4 map, mget, mset, fget](#74-map-mget-mset-fget)
  - [7.5 print and the font](#75-print-and-the-font)
- [8. Input: btn and btnp](#8-input-btn-and-btnp)
- [9. Behaviour the manual leaves unspecified](#9-behaviour-the-manual-leaves-unspecified)
- [10. Candidate API subset for the first version](#10-candidate-api-subset-for-the-first-version)
- [11. Open questions](#11-open-questions)
- [Appendix A. Palette](#appendix-a-palette)
- [Appendix B. Keyboard mapping](#appendix-b-keyboard-mapping)
- [Appendix C. Font image](#appendix-c-font-image)
- [Appendix D. Sources](#appendix-d-sources)

## 1. Question and short answer

**Question:** for the features the first version's game needs (clearing the
screen, rectangles, sprites, the tile map, text, buttons and frame timing),
how exactly does PICO-8 behave, and which of PICO-8's assets may pico-f8
reuse?

**Short answer:**

- The manual specifies most of what we need: frame timing, memory layout,
  pixel packing, draw state, sprite transparency, map drawing, text size and
  button repeat timing ([4](#4-program-structure-and-timing) to
  [8](#8-input-btn-and-btnp)).
- **The palette and the font are CC-0** (public domain), so we can use them
  exactly ([3](#3-what-we-may-reuse)).
- Some details are not in the manual, for example whether rectangle corners
  are inclusive. pico-f8 has to choose its own behaviour for these;
  [9](#9-behaviour-the-manual-leaves-unspecified) proposes choices.

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| Games are written in C; no Lua anywhere | From user (2026-12-03) | Decided |
| Non-goal: copying PICO-8's proprietary assets (boot screen, editors, runtime) | Architecture draft (author unclear) | Assumed |
| The first version runs a small original road-crossing game; more features come later | From user (2026-12-19) | Decided |
| Input for the first version is a keyboard only | From user (2026-12-19) | Decided |
| PICO-8 0.2.x is the eventual feature target | From user (confirmed 2026-12-19) | Decided |

## 3. What we may reuse

The PICO-8 FAQ answers "Can I use the PICO-8 palette and/or font for
something?" with: "Yes, please do. The palette and font are both available
under a CC-0 license." (signed by zep, PICO-8's author).

| Asset | Licence | Use in pico-f8 |
|---|---|---|
| 16-colour palette | CC-0 (FAQ) | Use exactly ([Appendix A](#appendix-a-palette)) |
| Default font | CC-0 (FAQ) | Use the official font image ([Appendix C](#appendix-c-font-image)) |
| Extra 16 colours (128–143) | Not covered by name; values come from screenshots measured by the community | Not needed for the first version |
| PICO-8 logo | Separate FAQ rule: allowed only where it can't be confused with an official product | Do not use |
| Runtime, editors, boot screen, carts | Proprietary | Do not use |

Everything else in this document is **behaviour**, taken from the manual's
descriptions, which pico-f8 reimplements in its own code.

## 4. Program structure and timing

*Manual.* A PICO-8 program defines callbacks:

- `_init()` runs once at startup.
- `_update()` runs at 30 fps, and `_draw()` once per visible frame.
- If `_update60()` is defined instead, both run at 60 fps.
- If drawing can't keep up at 30 fps, PICO-8 drops to 15 fps and calls the
  update function twice per drawn frame. At 60 fps it drops to 30 fps.
- Button "pressed this frame" state (`btnp`) is reset at the start of each
  update call.

pico-f8's SDK already mirrors this with `pf8_init`, `pf8_update` and
`pf8_draw`, and a frame-rate flag in the cart (see the existing
[api.md](../api.md)).

## 5. Memory layout

### 5.1 Address map

![PICO-8 address space and pixel packing](img/r1-memory-layout.svg)

*Manual*, base RAM layout:

| Address | Contents |
|---|---|
| `0x0000` | Sprite sheet, sprites 0–127 |
| `0x1000` | Shared: sprites 128–255, or map rows 32–63 |
| `0x2000` | Map, rows 0–31 |
| `0x3000` | Sprite flags |
| `0x3100` | Music patterns |
| `0x3200` | Sound effects |
| `0x4300` | General use |
| `0x5600` | Custom font (if defined) |
| `0x5E00` | Persistent cart data (256 bytes) |
| `0x5F00` | Draw state, then hardware state (`0x5F40`) and GPIO (`0x5F80`) |
| `0x6000` | Screen (8 KB) |
| `0x8000` | General use |

pico-f8's GPU keeps its own copy of the graphics regions in its video memory
at the same addresses, and the SDK maps the rest
(architecture draft, [api.md](../api.md)).

### 5.2 Pixels, sprites, map and flags

- **Pixels.** *Manual:* "2 pixels per byte: low bits encode the left pixel
  of each pair." This applies to the sprite sheet and the screen.
- **Sprite sheet.** *Manual:* 256 sprites of 8×8 pixels that "can be thought
  of as a 128x128 pixel image". *From Claude, assumed (common knowledge, not
  stated):* sprite `n` is at sheet position (`(n % 16) × 8`, `(n / 16) × 8`),
  so 16 sprites per row. A sheet row is 128 pixels = 64 bytes, so each
  8×8 sprite is 8 runs of 4 bytes, 64 bytes apart, not 32 contiguous bytes.
- **Map.** *Manual:* one byte per cell, holding a sprite number; 128×32
  cells, or 128×64 using the shared region. Cell (x, y) is at
  `0x2000 + y × 128 + x` for rows 0–31 (*from Claude, inferred*).
- **Sprite flags.** *Manual:* 8 flags per sprite, numbered 0–7, stored from
  `0x3000`; one byte per sprite (*inferred*).

## 6. Draw state

*Manual:* "All of PICO-8's drawing operations are subject to the current draw
state", which includes:

| State | Set with | Default | Notes |
|---|---|---|---|
| Camera | `camera(x, y)` | (0, 0) | Subtracted from all drawing coordinates |
| Clip rectangle | `clip(x, y, w, h)` | Full screen | `cls` also resets it |
| Draw colour | `color(c)` | Not stated ([9](#9-behaviour-the-manual-leaves-unspecified)) | `color()` with no argument sets 6. `print` and `cursor` with a colour argument also change it |
| Draw palette | `pal(c0, c1)` | Identity | Recolours pixels as they are drawn |
| Screen palette | `pal(c0, c1, 1)` | Identity | Applied to the whole screen at the end of the frame |
| Transparency | `palt(c, t)` | Only colour 0 transparent | Observed by `spr`, `sspr`, `map`, `tline` |

`pal()` with no arguments resets all palettes and transparency.

## 7. Drawing functions

### 7.1 cls

*Manual:* `cls(col)` clears the screen to `col` (default 0) and resets the
clip rectangle. The manual does not say that `cls` resets the text cursor;
pico-f8's draft API says it does ([9](#9-behaviour-the-manual-leaves-unspecified)).

### 7.2 rect and rectfill

*Manual:* `rect` / `rectfill(x0, y0, x1, y1, col)` draw an outline or a filled
rectangle "with corners at (X0, Y0), (X1, Y1)". Inclusive corners and
reversed corners are not specified
([9](#9-behaviour-the-manual-leaves-unspecified)).

### 7.3 spr

*Manual:* `spr(n, x, y, w, h, flip_x, flip_y)` draws sprite `n` (0–255) at
(x, y). `w` and `h` (default 1) are how many sprites wide and tall to draw,
so `spr(16, x, y, 2, 2)` draws sprites 16, 17, 32 and 33 as one 16×16 image.
`flip_x` / `flip_y` mirror horizontally / vertically. Colour 0 is transparent
by default (see `palt` in [6](#6-draw-state)).

### 7.4 map, mget, mset, fget

*Manual:* `map(tile_x, tile_y, sx, sy, tile_w, tile_h, layers)` draws a block
of map cells starting at cell (`tile_x`, `tile_y`) at screen pixel
(`sx`, `sy`). Each cell draws the 8×8 sprite whose number it holds.

- Sprite 0 means "empty" and is not drawn.
- `tile_w` / `tile_h` default to the whole map.
- `layers` is a flag mask: when given, only sprites with a matching sprite
  flag are drawn. A road-crossing game could use this to draw, for example,
  only the road layer.
- `mget(x, y)` / `mset(x, y, v)` read and write one cell; `mget` outside the
  map returns 0. `fget(n, f)` reads flag `f` of sprite `n`.

### 7.5 print and the font

*Manual:*

- `print(str, x, y, col)` draws text. Characters are 4 pixels wide and
  6 pixels tall by default (a 3×5 glyph plus spacing).
- It returns "the right-most x position that occurred while printing"; the
  manual's example `print("HOGE", 0, -20)` returns 16.
- A colour passed to `print` stays as the draw colour afterwards.
- Without x and y, text goes at the cursor and a newline is added.
- PICO-8 has no separate upper and lower case. The font has two sets of
  letters: lowercase character codes draw as normal capitals, and uppercase
  codes draw as a smaller "puny" style ([Appendix C](#appendix-c-font-image)).
  *Other source* (the font image itself); the manual only says PICO-8 shows
  upper-case characters.

## 8. Input: btn and btnp

*Manual:*

- Buttons 0–5 are left, right, up, down, O and X. Players 0–7.
- `btn(b, p)` is true while the button is held.
- `btnp(b, p)` is true on the frame the button is pressed, then repeats:
  "after 15 frames, returning true every 4 frames after that (at 30fps --
  double that at 60fps)". Poking `0x5F5C` / `0x5F5D` changes the initial
  delay and repeat interval; 255 means never repeat.
- Player 0's keys are the arrow keys for the D-pad, Z, C or N for O, and
  X, V or M for X ([Appendix B](#appendix-b-keyboard-mapping)).

With keyboard-only input in the first version
([2](#2-decisions-this-research-starts-from)), the PS reads the keyboard and
sets player 0's button bits using this mapping.

*From user:* pico-f8 runs at 60 fps, so `btnp` repeats after 30 frames and
then every 8 frames, the same timing in seconds as PICO-8 at 30 fps.

## 9. Behaviour the manual leaves unspecified

pico-f8 needs a defined answer for each of these, because the C reference
model and the hardware must agree exactly. The proposals are *from Claude,
tentative*, chosen to match what PICO-8 programs are commonly written to
expect.

| ID | Behaviour | Proposal |
|---|---|---|
| R1-U1 | `rect` / `rectfill` corners | Both corners inclusive: `rectfill(0, 0, 1, 1)` fills 4 pixels |
| R1-U2 | Reversed corners (`x0 > x1` or `y0 > y1`) | Swap them, so drawing is the same either way |
| R1-U3 | Fractional sprite sizes (`spr` with `w` = 1.5) | Not applicable: pico-f8's API takes `int` sizes |
| R1-U4 | Initial draw colour at startup | 6 (light grey), the same as `color()` with no argument |
| R1-U5 | `palt` bitmask bit order | Colour `i` is bit `15 − i`, as the manual's example implies |
| R1-U6 | Does `cls` reset the text cursor? | Yes, to (0, 0), as the draft [gpu-api.md](../gpu-api.md) says |
| R1-U7 | Sprite `n`'s position on the sheet | Row-major, 16 per row ([5.2](#52-pixels-sprites-map-and-flags)) |
| R1-U8 | Pixels drawn off-screen | Discarded; nothing wraps |

## 10. Candidate API subset for the first version

*From Claude, tentative.* The game will settle the exact list during M1. A
road-crossing game most likely needs:

| Area | Functions |
|---|---|
| Frame loop | `pf8_init`, `pf8_update`, `pf8_draw`, frame flip |
| Screen | `cls`, `rectfill`, `rect` |
| Sprites and map | `spr` (with flips), `map`, `mget`, `fget` |
| Text | `print` with the default font |
| Draw state | `camera`, `color`, `pal`, `palt` |
| Input | `btn`, `btnp` (player 0) |
| Other | `rnd`, `time` |

Not needed for the first version: lines, circles, ovals, `sspr`, `tline`
(and therefore GPU floats), fill patterns, clip, the extra colours, screen
modes and all other 0.2.x display features.

## 11. Open questions

None. Answered (*from user*, 2026-12-19):

- The unspecified-behaviour proposals R1-U1 to R1-U8 in
  [9](#9-behaviour-the-manual-leaves-unspecified) are accepted.

- The project owner does not own PICO-8, and matching it exactly does not
  matter. The proposals in [9](#9-behaviour-the-manual-leaves-unspecified)
  stand on their own and are not checked against PICO-8.
- The game runs at **60 fps**. `btnp` therefore repeats after 30 frames,
  then every 8 ([8](#8-input-btn-and-btnp)).

## Appendix A. Palette

Default palette, CC-0 per the PICO-8 FAQ. Names are the manual's; hex values
are from Nerdy Teachers' colour guide (the manual gives names only).

| Index | Name | Hex |
|---|---|---|
| 0 | black | `#000000` |
| 1 | dark blue | `#1D2B53` |
| 2 | dark purple | `#7E2553` |
| 3 | dark green | `#008751` |
| 4 | brown | `#AB5236` |
| 5 | dark gray | `#5F574F` |
| 6 | light gray | `#C2C3C7` |
| 7 | white | `#FFF1E8` |
| 8 | red | `#FF004D` |
| 9 | orange | `#FFA300` |
| 10 | yellow | `#FFEC27` |
| 11 | green | `#00E756` |
| 12 | blue | `#29ADFF` |
| 13 | indigo | `#83769C` |
| 14 | pink | `#FF77A8` |
| 15 | peach | `#FFCCAA` |

Extra colours 128–143, for later milestones. Same source; a Lexaloffle forum
post notes these were measured from screenshots and may not be exact.

| Index | Hex | Index | Hex | Index | Hex | Index | Hex |
|---|---|---|---|---|---|---|---|
| 128 | `#291814` | 132 | `#742F29` | 136 | `#BE1250` | 140 | `#065AB5` |
| 129 | `#111D35` | 133 | `#49333B` | 137 | `#FF6C24` | 141 | `#754665` |
| 130 | `#422136` | 134 | `#A28879` | 138 | `#A8E72E` | 142 | `#FF6E59` |
| 131 | `#125359` | 135 | `#F3EF7D` | 139 | `#00B543` | 143 | `#FF9D81` |

## Appendix B. Keyboard mapping

*Manual*, default keys:

| Button | Number | Player 0 | Player 1 |
|---|---|---|---|
| Left / right / up / down | 0–3 | Arrow keys | S, F, E, D |
| O | 4 | Z, C, N | Left Shift |
| X | 5 | X, V, M | Tab, W, Q, A |

## Appendix C. Font image

The official font image is `https://www.lexaloffle.com/gfx/pico8_font.png`:
128×85 pixels, black and white. Characters are laid out 16 per row by
character code, starting with code 32 (space) on the third row. Each cell is
8 pixels wide; the first 128 codes use 4-pixel-wide glyphs (3×5 pixels drawn),
and codes 128 and up are 8-pixel-wide symbols. The two rows of letters are
the normal capitals (codes 97–122) and the "puny" capitals (codes 65–90).

The Rust crate `embedded-picofont` and the Go package `elgopher/pi/picofont`
both embed this font and state the CC-0 licence; they are useful
cross-checks when converting the image into the SDK's font data in M1.

## Appendix D. Sources

- PICO-8 manual v0.2.7: <https://www.lexaloffle.com/dl/docs/pico-8_manual.html>
- PICO-8 FAQ (palette and font licence, logo rule):
  <https://www.lexaloffle.com/pico-8.php?page=faq>
- Nerdy Teachers colour guide (palette hex values):
  <https://nerdyteachers.com/PICO-8/Guide/Colors>
- Lexaloffle forum post on the extra colours' measured values:
  <https://lexaloffle.com/bbs/?pid=69781>
- embedded-picofont: <https://docs.rs/crate/embedded-picofont/0.2.0>
- elgopher/pi picofont: <https://pkg.go.dev/github.com/elgopher/pi@v0.35.0/picofont>
