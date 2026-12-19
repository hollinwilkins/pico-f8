# pico-f8 GPU API (`pf8g_`)

Status: draft for review. The C interface to the graphics processor: drawing,
draw state, video memory and frame presentation. Nothing else. The rest of
the SDK (program structure, input, sound, memory address map, carts) is in
[api.md](api.md) and builds on this API.

Each call is listed with how it reaches the hardware. The command words for
the calls the first game uses are fixed in
[Command encoding](#command-encoding-first-version-subset); the rest are fixed
when those features are built.

## Conventions

- Header: `#include <pf8g.h>` (also included by `<pf8.h>`). Every public
  function, type, macro and constant starts with `pf8g_` / `PF8G_`.
- **Scope.** The GPU knows only about drawing. No call here refers to carts,
  sound, input, save data or the PICO-8-style address map.
- **Types.** `int` for pixel coordinates, colours, indices, sizes and VRAM
  addresses; `float` only where a command needs fractions (`pf8g_tline`);
  `bool` for flags. Callers convert `float` → `int` themselves.
- **Colours.** 0–15. Screen palette entries may also be 128–143 (the extra
  colours).
- **Coordinates.** (0, 0) is the top-left pixel; x grows right, y grows down.
- **Descriptor structs.** Calls with more than six parameters take a pointer
  to a `pf8g_<name>_desc` struct. Use a C99 compound literal with designated
  initializers; omitted fields are zero, and each descriptor is defined so
  zero is the sensible default where one exists. The descriptor is read
  during the call, so a temporary is fine:

  ```c
  pf8g_spr(&(pf8g_spr_desc){ .n = 16, .x = px, .y = py, .flip_x = facing_left });
  ```
- **Current colour.** Shapes and text take no colour argument: they draw in
  the current colour, which only `pf8g_set_color` changes (*from user*).
  `pf8g_cls` keeps its colour, since it clears rather than draws, and does
  not change the current colour.
- **How a call reaches the GPU** (column "Path"):
  - **Q** — queued: packed into command words and written to the command
    FIFO. Returns immediately (stalls only if the FIFO is full).
  - **S** — synchronous: waits for the FIFO to drain, then reads VRAM.
  - **REG** — reads a GPU status register.
  - **CPU** — runs entirely in the library on the RISC-V core.
- Writes to VRAM are queued, so they stay in order with draws and never
  stall. Reads are synchronous.

## Frames and synchronisation

| Function | Path | Notes |
|---|---|---|
| `void pf8g_flip(void)` | Q + REG | End the frame: the GPU copies the draw target to the display buffer; waits for vsync. |
| `void pf8g_sync(void)` | S | Wait until all queued commands have finished. |
| `int pf8g_queue_free(void)` | REG | Free words in the command FIFO. |
| `bool pf8g_idle(void)` | REG | True when the FIFO is empty and the GPU is not drawing. |

## Draw state

| Function | Path | Notes |
|---|---|---|
| `void pf8g_cls(int col)` | Q | Clear the draw target to `col`; resets clip and text cursor. |
| `void pf8g_camera(int x, int y)` | Q | Offset subtracted from all draw coordinates. |
| `void pf8g_clip(int x, int y, int w, int h)` | Q | Clip rectangle in screen space. |
| `void pf8g_clip_reset(void)` | Q | Full-screen clip. |
| `void pf8g_set_color(int col)` | Q | Set the current colour, used by shapes and text. Starts as 6. |
| `void pf8g_cursor(int x, int y)` | Q | Text cursor for `pf8g_print_cursor`. |
| `void pf8g_pal(int c0, int c1, int which)` | Q | Remap `c0` → `c1` in the draw (`PF8G_PAL_DRAW`), screen (`PF8G_PAL_SCREEN`) or secondary (`PF8G_PAL_SECONDARY`) palette. |
| `void pf8g_pal_reset(void)` | Q | Reset all palettes and transparency. |
| `void pf8g_palt(int col, bool transparent)` | Q | Set sprite transparency for one colour. |
| `void pf8g_palt_mask(int mask)` | Q | Set transparency for all 16 colours (bit 15 = colour 0). |
| `void pf8g_fillp(int pattern, int flags)` | Q | 4×4 fill pattern (16 bits). `flags`: `PF8G_FILLP_TRANSPARENT`, `PF8G_FILLP_SPRITES`, `PF8G_FILLP_SECONDARY`. |

## Primitives

| Function | Path | Notes |
|---|---|---|
| `void pf8g_pset(int x, int y)` | Q | |
| `int pf8g_pget(int x, int y)` | S | |
| `void pf8g_line(int x0, int y0, int x1, int y1)` | Q | |
| `void pf8g_rect(int x0, int y0, int x1, int y1)` | Q | Corners inclusive. |
| `void pf8g_rectfill(int x0, int y0, int x1, int y1)` | Q | |
| `void pf8g_rrect(int x, int y, int w, int h, int r)` | Q | Rounded rectangle. |
| `void pf8g_rrectfill(int x, int y, int w, int h, int r)` | Q | |
| `void pf8g_circ(int x, int y, int r)` | Q | |
| `void pf8g_circfill(int x, int y, int r)` | Q | |
| `void pf8g_oval(int x0, int y0, int x1, int y1)` | Q | Ellipse in a bounding box. |
| `void pf8g_ovalfill(int x0, int y0, int x1, int y1)` | Q | |

## Sprites and map

| Function | Path | Notes |
|---|---|---|
| `void pf8g_spr(const pf8g_spr_desc *d)` | Q | Fields: `n, x, y, w, h, flip_x, flip_y`. `w`/`h` in sprites; 0 means 1. |
| `void pf8g_sspr(const pf8g_sspr_desc *d)` | Q | Fields: `sx, sy, sw, sh, dx, dy, dw, dh, flip_x, flip_y`. Stretch a sprite-sheet region; `dw`/`dh` of 0 mean `sw`/`sh`. |
| `int pf8g_sget(int x, int y)` | S | Sprite sheet pixel. |
| `void pf8g_sset(int x, int y, int col)` | Q | |
| `int pf8g_fget(int n)` | S | All 8 flags of sprite `n`. |
| `bool pf8g_fget_bit(int n, int bit)` | S | |
| `void pf8g_fset(int n, int flags)` | Q | |
| `void pf8g_fset_bit(int n, int bit, bool on)` | Q | |
| `void pf8g_map(const pf8g_map_desc *d)` | Q | Fields: `cel_x, cel_y, sx, sy, cel_w, cel_h, layers`. `cel_w`/`cel_h` of 0 mean "to the map edge"; `layers` is a sprite-flag mask (0 = all). |
| `int pf8g_mget(int x, int y)` | S | |
| `void pf8g_mset(int x, int y, int n)` | Q | |
| `void pf8g_tline(const pf8g_tline_desc *d)` | Q | Fields: `int x0, y0, x1, y1; float mx, my, mdx, mdy; int layers`. Textured line sampling the map; `mx`/`my` in cells, `mdx`/`mdy` per pixel (no zero defaults except `layers`). Floats are sent as IEEE-754 single. |

## Text

| Function | Path | Notes |
|---|---|---|
| `int pf8g_print(const char *s, int x, int y)` | Q | Returns the x just past the last character (computed on the CPU from glyph widths). Supports P8SCII control codes. |
| `int pf8g_print_cursor(const char *s)` | Q | Print at the text cursor, then advance it. |

The library walks the string and handles control codes; each glyph is queued
as a blit from the font in VRAM (the built-in font, or one the caller
uploaded and selected with `pf8g_font_base`).

## Display (0.2.x screen features)

| Function | Path | Notes |
|---|---|---|
| `void pf8g_screen_mode(int mode)` | Q | Stretch / mirror / flip modes (`PF8G_MODE_*`). |
| `void pf8g_scanline_palette(const int line_mask[8])` | Q | Per-scanline choice of screen vs secondary palette (128 bits). |
| `void pf8g_bitplane_mask(int read, int write)` | Q | Bitplane read/write masks. |

## Video memory (VRAM)

64 KB owned by the GPU, with no fixed layout. Base registers say where each
resource lives; changing them is how the 0.2.x remapping features work.

| Function | Path | Notes |
|---|---|---|
| `void pf8g_screen_base(int addr)` | Q | Draw target (default `0x6000`). |
| `void pf8g_sprite_base(int addr)` | Q | Sprite sheet (default `0x0000`). |
| `void pf8g_map_base(int addr, int width)` | Q | Map and its width in cells (default `0x2000`, 128). |
| `void pf8g_flags_base(int addr)` | Q | Sprite flags (default `0x3000`). |
| `void pf8g_font_base(int addr)` | Q | Font (default `0x5600`). |
| `void pf8g_vram_write(int dst, const void *src, int len)` | Q | Copy bytes from CPU memory into VRAM. |
| `void pf8g_vram_fill(int dst, int val, int len)` | Q | |
| `void pf8g_vram_copy(int dst, int src, int len)` | Q | Within VRAM, done by the GPU. |
| `void pf8g_vram_read(void *dst, int src, int len)` | S | Copy bytes from VRAM into CPU memory. |
| `void pf8g_reset(void)` | Q | Restore default base registers and draw state. |

The defaults mirror PICO-8's layout so the SDK's PICO-8-style address map
lines up with VRAM, but the GPU does not depend on them.

## Command encoding (first-version subset)

Fixed in milestone M1; the source of truth is
[`sdk/include/pf8g_cmd.h`](../sdk/include/pf8g_cmd.h). Every command is a
header word followed by its argument words:

```
header: [31:24] opcode  [23:16] argument word count  [15:0] flags
point:  [15:0] x  [31:16] y   (both signed 16-bit)
```

| Opcode | Command | Flags | Arguments |
|---|---|---|---|
| `0x01` | `RESET` | — | — |
| `0x02` | `CLS` | colour | — |
| `0x03` | `CAMERA` | — | offset (point) |
| `0x04` | `SET_COLOR` | colour | — |
| `0x05` | `PAL` | `[3:0]` from, `[7:4]` to, `[8]` 1 = screen palette | — |
| `0x06` | `PAL_RESET` | — | — |
| `0x07` | `PALT` | transparency mask, bit 15 = colour 0 | — |
| `0x10` / `0x11` | `RECT` / `RECTFILL` | — | corner, corner (points) |
| `0x20` | `SPR` | `[0]` flip x, `[1]` flip y | `[7:0]` sprite, `[15:8]` width, `[23:16]` height (sprites); position (point) |
| `0x21` | `MAP` | layer mask | first cell, size in cells, screen position (points) |
| `0x22` | `GLYPH` | — | character code; position (point) |
| `0x30` | `VRAM_WRITE` | — | address, byte count, then the bytes, 4 per word, first byte in bits 7:0 |
| `0x31` | `VRAM_READ` | — | address, byte count (at most 4 096: more is an error); the bytes come back through the read-back port, packed the same way |
| `0x40` | `FLIP` | — | — |

Rules settled at the M1 review (*from user*):

- Only `SET_COLOR` changes the current colour. `RECT`, `RECTFILL` and
  `GLYPH` carry no colour and draw in the current one; `CLS` clears in its
  own colour and leaves the current one alone. This differs from PICO-8,
  where a colour passed to any call also becomes the current colour.
- `pf8g_print` sends one `GLYPH` per character. Character codes 0–15 hold
  the font's header, so they are skipped; `\n` returns to the starting x and
  moves down 6 pixels.
- The map is 128 × 32 cells at `0x2000`. PICO-8's extra 32 rows shared with
  the sprite sheet are not supported yet.
- Text has upper and lower case. The default font
  ([`sdk/assets/pf8_font.png`](../sdk/assets/pf8_font.png)) takes PICO-8's
  capitals, moves them to codes 65–90, and adds lower-case letters drawn
  for pico-f8 at 97–122. Lower-case letters are 3 pixels high, and the tails
  of g, j, p, q and y use the line's sixth row. This differs from PICO-8,
  which draws lower-case codes as capitals.

Settled during M2 (*from user*, [M2-Q1](planning/milestone2.md#6-open-questions)):

- One `VRAM_READ` reads at most 4 096 bytes (`PF8G_VRAM_READ_MAX`), what the
  read-back port holds. A longer one is a malformed command: it counts an
  error and sends nothing. `pf8g_vram_read` splits longer reads itself.

## Open questions

None yet.
