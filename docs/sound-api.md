# pico-f8 sound API (`pf8s_`)

Status: draft for review. The C interface to the sound unit: playing SFX and
music, streaming PCM, querying playback, and loading sound data. Nothing else.
The rest of the SDK is in [api.md](api.md) and builds on this API.

Command encodings are not fixed here; each call is listed with how it reaches
the hardware.

## Conventions

- Header: `#include <pf8s.h>` (also included by `<pf8.h>`). Every public
  function, type, macro and constant starts with `pf8s_` / `PF8S_`.
- **Scope.** The sound unit knows only about sound. No call here refers to
  carts, graphics, input, save data or the PICO-8-style address map.
- **Types.** `int` throughout; `bool` for flags.
- **Descriptor structs.** Same rule as the rest of the SDK: calls with more
  than six parameters take a `pf8s_<name>_desc` struct (none do yet).
- **How a call reaches the sound unit** (column "Path"):
  - **Q** — queued: written to the sound unit's command FIFO. Returns
    immediately (stalls only if the FIFO is full).
  - **S** — synchronous: waits for the FIFO to drain, then reads.
  - **REG** — reads a sound unit status register.

## Playback

| Function | Path | Notes |
|---|---|---|
| `void pf8s_sfx(int n, int channel, int offset, int length)` | Q | Play SFX `n` (0–63) from note `offset` for `length` notes (0 = to the end). `channel` -1 = any free channel. |
| `void pf8s_sfx_stop(int channel)` | Q | Stop a channel (-1 = all channels). |
| `void pf8s_sfx_release(int channel)` | Q | Leave the SFX's loop and play to its end (-1 = all channels). |
| `void pf8s_music(int pattern, int fade_ms, int channel_mask)` | Q | Start music at `pattern` (0–63), fading in over `fade_ms`. `channel_mask` reserves channels for music (0 = any). |
| `void pf8s_music_stop(int fade_ms)` | Q | Stop music, fading out over `fade_ms`. |

## Status

| Function | Path | Notes |
|---|---|---|
| `int pf8s_sfx_playing(int channel)` | REG | SFX number on a channel, or -1. |
| `int pf8s_note_playing(int channel)` | REG | Note index within that SFX, or -1. |
| `int pf8s_music_pattern(void)` | REG | Current pattern, or -1. |
| `int pf8s_music_patterns_played(void)` | REG | Patterns played since `pf8s_music` started. |
| `int pf8s_music_ticks(void)` | REG | Ticks played in the current pattern. |

## PCM streaming

| Function | Path | Notes |
|---|---|---|
| `int pf8s_pcm_write(const unsigned char *samples, int len)` | Q | Queue 8-bit unsigned samples at 5 512 Hz; returns how many were accepted. |
| `int pf8s_pcm_free(void)` | REG | Free space in the PCM buffer, in samples. |

## Sound memory

The sound unit owns its own memory holding music patterns and SFX in
PICO-8's format. Offsets below are relative to the start of that memory.

| Offset | Size | Contents |
|---|---|---|
| `0x0000` | 256 B | 64 music patterns × 4 bytes |
| `0x0100` | 4 352 B | 64 SFX × 68 bytes (32 notes × 2 bytes + 4 bytes of settings) |

SFX 0–7 also serve as custom instruments for other SFX.

| Function | Path | Notes |
|---|---|---|
| `void pf8s_mem_write(int dst, const void *src, int len)` | Q | Copy bytes from CPU memory into sound memory. |
| `void pf8s_mem_read(void *dst, int src, int len)` | S | Copy bytes from sound memory into CPU memory. |
| `void pf8s_reset(void)` | Q | Stop all playback and clear sound memory. |

Writes to an SFX that is currently playing take effect from the next note.

## Open questions

None yet.
