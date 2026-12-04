# pico-f8 SDK API (`pf8_`)

Status: draft for review. The console-level C API that games are written
against. It is split into three layers:

| Prefix | Document | Covers |
|---|---|---|
| `pf8g_` | [gpu-api.md](gpu-api.md) | Graphics processor: drawing, draw state, VRAM, frames |
| `pf8s_` | [sound-api.md](sound-api.md) | Sound unit: SFX, music, PCM, sound memory |
| `pf8_` | this document | Everything that ties the console together: program structure, carts, the PICO-8-style address map, input, math, save data, system |

The GPU and sound unit know nothing about each other or about carts; any
behaviour that spans devices lives here, built on `pf8g_` and `pf8s_` calls.

## Conventions

- Header: `#include <pf8.h>`, which also includes `<pf8g.h>` and `<pf8s.h>`.
  Every public symbol in this layer starts with `pf8_` / `PF8_`.
- **Types.** `int` for coordinates, indices, sizes, addresses; `float` for
  math; `bool` for flags. Callers convert `float` → `int` themselves.
- **Coordinates.** (0, 0) is the top-left pixel; x grows right, y grows
  down. Math functions are standard and do not adjust for this.
- **Descriptor structs.** In every layer, calls with more than six parameters
  take a pointer to a `<prefix><name>_desc` struct, filled with a C99 compound
  literal; omitted fields are zero, and zero is the sensible default where one
  exists.
- **Path** column: **CPU** runs in the library; **REG** reads/writes a
  register; **dev** means the call is routed to `pf8g_`/`pf8s_` functions, so
  it may queue or sync as described in those documents.

## Program structure

The runtime owns `main()`. A game defines any of these callbacks:

```c
void pf8_init(void);    // once, after the cart's assets are uploaded
void pf8_update(void);  // every frame, before draw
void pf8_draw(void);    // every frame; the runtime calls pf8g_flip() afterwards
```

Frame rate (30 or 60 Hz) is set by a flag in the `.pf8` header. If
`pf8_update`/`pf8_draw` overrun a frame, the runtime skips draws to catch up.

At startup, before `pf8_init`, the runtime resets the GPU and sound unit
(`pf8g_reset`, `pf8s_reset`) and uploads the cart's asset sections with
`pf8g_vram_write` and `pf8s_mem_write`.

| Function | Path | Notes |
|---|---|---|
| `float pf8_time(void)` | REG | Seconds since the cart started. |

## Memory

### PICO-8-style address space

The library presents one 64 KB address space with PICO-8's layout and routes
each range to the device that owns it. The hardware has no such unified map.

| Range | Routed to |
|---|---|
| `0x0000–0x30FF` sprites, map, flags | GPU VRAM, same address (`pf8g_vram_*`) |
| `0x3100–0x42FF` music, SFX | sound memory at `addr - 0x3100` (`pf8s_mem_*`) |
| `0x4300–0x55FF` general use | CPU RAM |
| `0x5600–0x5DFF` font | GPU VRAM, same address |
| `0x5E00–0x5EFF` save data | CPU RAM (see *Persistent data*) |
| `0x5F00–0x5FFF` draw/hardware state | not addressable; use the `pf8g_`/`pf8s_` calls |
| `0x6000–0xFFFF` screen, extended memory | GPU VRAM, same address |

| Function | Path | Notes |
|---|---|---|
| `int pf8_peek(int addr)` / `pf8_peek2` / `pf8_peek4` | dev / CPU | 8/16/32-bit reads. |
| `void pf8_poke(int addr, int v)` / `pf8_poke2` / `pf8_poke4` | dev / CPU | 8/16/32-bit writes. |
| `void pf8_memcpy(int dst, int src, int len)` | dev / CPU | VRAM-to-VRAM becomes `pf8g_vram_copy`; other combinations are done by the library. |
| `void pf8_memset(int dst, int val, int len)` | dev / CPU | |
| `void pf8_upload(int dst, const void *src, int len)` | dev / CPU | Copy from CPU memory into the address space. |
| `void pf8_download(void *dst, int src, int len)` | dev / CPU | Copy from the address space into CPU memory. |

Accesses that span device boundaries are split by the library.

### Cart buffer

| Function | Path | Notes |
|---|---|---|
| `void pf8_reload(int dst, int src, int len)` | dev | Restore a range of the address space from the cart's original asset data. |
| `const void *pf8_cart_data(void)` / `int pf8_cart_size(void)` | CPU | The whole loaded `.pf8` file, read-only. |

When the PS loads a cart it copies the entire `.pf8` file into a read-only
buffer in the RISC-V address space. `pf8_reload` finds the asset section
covering `src` there and uploads those bytes again through the device calls.

## Input

| Function | Path | Notes |
|---|---|---|
| `bool pf8_btn(int b, int player)` | REG | `b` is `PF8_LEFT`, `PF8_RIGHT`, `PF8_UP`, `PF8_DOWN`, `PF8_O`, `PF8_X`. |
| `bool pf8_btnp(int b, int player)` | CPU | Pressed this frame, with PICO-8-style key repeat. |
| `int pf8_btn_mask(int player)` | REG | All buttons as a bitmask. |

Up to 8 players. Button state is written by the PS from USB gamepads.

## Math (all CPU, `float`)

| Function | Notes |
|---|---|
| `float pf8_flr(float x)`, `pf8_ceil(float x)` | |
| `float pf8_abs(float x)`, `pf8_sgn(float x)` | `sgn(0)` = 1, as in PICO-8. |
| `float pf8_min(float a, float b)`, `pf8_max`, `pf8_mid(float a, float b, float c)` | |
| `float pf8_sqrt(float x)` | |
| `float pf8_sin(float a)`, `pf8_cos(float a)` | Radians, standard sign (same as `sinf`/`cosf`). |
| `float pf8_atan2(float y, float x)` | Radians in [-π, π], same as `atan2f`. |
| `float pf8_rnd(float max)` | Uniform in [0, max). |
| `int pf8_rnd_int(int max)` | Uniform in [0, max). |
| `void pf8_srand(unsigned seed)` | |

Integer `min`/`max`/`abs` and bitwise operations use plain C.

## Persistent data

| Function | Path | Notes |
|---|---|---|
| `void pf8_cartdata(const char *id)` | REG | Open save slot `id`; the PS loads it into CPU RAM. |
| `int pf8_dget(int i)` / `void pf8_dset(int i, int v)` | CPU | 64 slots of 32-bit integers. |
| `float pf8_dgetf(int i)` / `void pf8_dsetf(int i, float v)` | CPU | Same slots, bits reinterpreted as float. |

The PS writes the save slot back to storage when it changes.

## System

| Function | Path | Notes |
|---|---|---|
| `float pf8_cpu_usage(void)` | REG | Fraction of the frame used by update + draw. |
| `int pf8_fps(void)` | REG | Target frame rate. |
| `void pf8_printh(const char *s)` | REG | Debug text to the PS console. |

PICO-8's `stat()` is replaced by typed functions here and in the GPU and
sound APIs.

## Omitted from PICO-8

- Lua-specific functions (tables, coroutines, strings): use C.
- `cstore`, `extcmd`, `load`, `run`, `serial` (except PCM, see
  `pf8s_pcm_write`), mouse/keyboard devkit mode: revisit later if needed.

## Open questions

None at the moment.
