# R5: Live video from the PL into the DisplayPort controller

Status: research complete. The decisive test, Option B on the board, was
done in [R8](r8-video-on-the-board.md), and it works.

**Provenance and status labels used in this document**

- *Measured*: observed on our KV260 (Ubuntu 24.04.2, kernel
  `6.8.0-1015-xilinx`) on 2026-12-19.
- *Documented*: stated in AMD or Linux documentation; source named.
- *From user*: decided by the project owner.
- *From Claude*: proposed or inferred by Claude; not decided until the user
  agrees.
- *Assumed* / *tentative* / *open*: we are proceeding on it but might change
  our minds / a leaning, not yet agreed / not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. How video reaches HDMI on the KV260](#3-how-video-reaches-hdmi-on-the-kv260)
- [4. The controller's live input](#4-the-controllers-live-input)
  - [4.1 Stream select register](#41-stream-select-register)
  - [4.2 Clock and timing source register](#42-clock-and-timing-source-register)
  - [4.3 Live pixel formats](#43-live-pixel-formats)
- [5. What the board's Linux driver does today](#5-what-the-boards-linux-driver-does-today)
- [6. Ways to get our pixels on screen](#6-ways-to-get-our-pixels-on-screen)
  - [6.1 Option A: let the driver run live mode](#61-option-a-let-the-driver-run-live-mode)
  - [6.2 Option B: Linux sets the mode, we switch to live](#62-option-b-linux-sets-the-mode-we-switch-to-live)
  - [6.3 Option C: configure the controller ourselves](#63-option-c-configure-the-controller-ourselves)
  - [6.4 Option D: go through memory](#64-option-d-go-through-memory)
  - [6.5 Comparison](#65-comparison)
- [7. Not yet answered](#7-not-yet-answered)
- [8. Open questions](#8-open-questions)
- [Appendix A. Board measurements](#appendix-a-board-measurements)
- [Appendix B. Sources](#appendix-b-sources)

## 1. Question and short answer

**Question:** can pico-f8's video, generated in the PL, be sent straight
into the PS DisplayPort controller's live input under Linux on the KV260,
and if not, what is the fallback?

**Short answer:**

- The controller has a live input selected by two registers, and their
  addresses and current values match AMD's register reference on our board
  ([4](#4-the-controllers-live-input)).
- AMD's newest Linux driver supports live input from the device tree, but
  the board's kernel has an **older driver** whose live support is unclear
  ([5](#5-what-the-boards-linux-driver-does-today)).
- *From Claude, tentative:* the most promising approach is to let Linux set
  up the display at 720p as it normally does, then switch the controller to
  the live input by writing those two registers
  ([6.2](#62-option-b-linux-sets-the-mode-we-switch-to-live)). This can only be
  tested once a PL design exists.
- A low-risk fallback exists: put the frame in DDR memory and let Linux
  display it as an ordinary framebuffer
  ([6.4](#64-option-d-go-through-memory)).

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| The PS runs Linux | Architecture draft; confirmed by user 2026-12-19 | Decided |
| Video goes out through the PS DisplayPort controller's live input, at 1280×720 60 Hz, with each pico-f8 pixel scaled 5×5 into a centred 640×640 image | Architecture draft; confirmed by user 2026-12-19 | Decided |
| The draft's plan if the Linux driver's live support proves unreliable: disable the driver and configure the controller from user space | Architecture draft (author unclear) | Assumed; refined in [6](#6-ways-to-get-our-pixels-on-screen) |

## 3. How video reaches HDMI on the KV260

![Video path: PL scanout or DDR frame, through the DisplayPort controller, to the splitter](img/r5-video-path.svg)

- The KV260's HDMI connector is not wired to the PL. Both the DisplayPort and
  HDMI connectors are fed by the **PS DisplayPort controller**, through a
  splitter chip on the carrier card (architecture draft).
- The controller has two input paths: **memory**, where its own DMA reads
  frames from DDR (this is how the Linux console is shown today), and
  **live**, where the PL supplies pixels, sync signals and a pixel clock.
- A **stream select** stage chooses the source for each of its two video
  streams; a blender combines them; the transmitter sends the result to the
  splitter.

## 4. The controller's live input

### 4.1 Stream select register

*Documented* (UG1087), `AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT` at `0xFD4AB070`:

| Bits | Field | Values |
|---|---|---|
| 1:0 | `VID_STREAM1_SEL` | 0 live video · 1 memory · 2 test pattern · 3 none |
| 3:2 | `VID_STREAM2_SEL` | 0 off · 1 graphics from memory · 2 graphics from live · 3 none |
| 5:4 | `AUD_STREAM1_SEL` | 0 live audio · 1 memory · 2 test pattern · 3 none |
| 6 | `AUD_STREAM2_SEL` | enable stream 2 from memory |

*Measured:* `0x00000057` on the running board: stream 1 none, stream 2
graphics from memory (the Linux console), audio from memory.

### 4.2 Clock and timing source register

*Documented* (UG1087), `AV_BUF_AUD_VID_CLK_SOURCE` at `0xFD4AB120`:

| Bit | Field | 0 | 1 |
|---|---|---|---|
| 0 | `VID_CLK_SRC` | PL clock (`dp_live_video_in_clk`) | PS clock |
| 1 | `AUD_CLK_SRC` | PL clock | PS clock |
| 2 | `VID_TIMING_SRC` | timing from the PL | internal timing |

*Measured:* `0x00000007` (all from the PS). For live video from our scanout,
bits 0 and 2 would be 0: **the PL supplies both the pixel clock and the
sync timing**, so our scanout block must generate the exact 1280×720 60 Hz
timing at 74.25 MHz itself (as the architecture draft already plans).

### 4.3 Live pixel formats

*Documented* (newest AMD driver's list of live formats): RGB 6 or 8 bits per
channel, YUV 4:2:2 and 4:4:4. pico-f8 would send RGB 8:8:8, 24 bits per
pixel. The exact signal names and widths of the PL-side live port, from the
TRM (UG1085, "Live Video Interface"), still need to be read
([R5-I1](#7-not-yet-answered)).

## 5. What the board's Linux driver does today

*Measured:*

- The display is driven by AMD's own driver from their kernel tree
  (`zynqmp-display`, part of their `xlnx-drm` framework), not the mainline
  Linux driver. Device-tree compatible: `xlnx,zynqmp-dpsub-1.7`.
- The device-tree node has ports 0–5. In AMD's binding, port 0 is the live
  video input from the PL and port 5 the DisplayPort output. **None of the
  ports has an endpoint**, so nothing is connected to the live input.
- The kernel image contains the clock name `dp_live_video_in_clk` and the
  names `ps_pclk` / `pl_pclk`, so the driver can at least choose between a PS
  and a PL pixel clock. It does **not** contain the newest driver's message
  "live video input requires PL clock".
- The current mode is 2560×1440, the KVM's preferred resolution. The KVM's
  capture also accepts 1920×1080 and lower.

*Documented* (newest AMD driver source, `linux-xlnx` master): connecting an
endpoint to port 0 or 1 switches the driver to live mode; it then uses the PL
clock and external timing, and creates **no** Linux display device, so
nothing else in Linux can draw to the screen. An older branch
(`xlnx_rebase_v6.6`) has no live-port code at all.

*From Claude, inferred:* the board's driver sits between these two
versions. Whether its live support works can only be found by trying it
([R5-I2](#7-not-yet-answered)).

## 6. Ways to get our pixels on screen

### 6.1 Option A: let the driver run live mode

Add an endpoint on port 0 and the PL clock in our device-tree overlay, and
let the driver configure everything.

- **For:** no custom low-level code.
- **Against:** the board's driver version is unclear about supporting this.
  Changing the display node's ports at run time may not be possible with an
  overlay; it may need a change to the base device tree and a reboot.

### 6.2 Option B: Linux sets the mode, we switch to live

1. Linux brings up the display at 1280×720 60 Hz as usual (forced with a
   kernel argument such as `video=DP-1:1280x720@60`, or by a program setting
   the mode). This trains the DisplayPort link.
2. The PL design starts the scanout block, running the same 720p timing
   from its own 74.25 MHz clock.
3. A small PS program maps the controller's registers and sets
   `VID_STREAM1_SEL` to live, turns off the memory graphics stream, and sets
   the video clock and timing source to the PL
   ([4](#4-the-controllers-live-input)).

- **For:** no driver changes; Linux does the hard part (link training); the
  switch is two register writes, easy to test and undo.
- **Against:** the driver doesn't know about the change and could overwrite
  it (on a mode change or when the console blanks); the PL timing must match
  the trained mode exactly. *From Claude, tentative: try first in M4.*

### 6.3 Option C: configure the controller ourselves

Disable the Linux driver in the device tree and run the full set-up sequence
from a user-space program, following AMD's bare-metal DisplayPort driver
(the architecture draft's fallback).

- **For:** full control; AMD documents the sequence for bare metal.
- **Against:** the most work (link training over the AUX channel, PHY set-up,
  hot-plug), and no Linux console on screen afterwards.

### 6.4 Option D: go through memory

Put each finished frame in DDR and let the controller's DMA show it, as it
already does for the console. Two variants:

- a PS program reads the GPU's 128×128 frame from the PL and writes the
  scaled 640×640 image into a Linux framebuffer each frame (about 1.6 MB per
  frame at 32 bits per pixel, about 98 MB/s at 60 fps, well within the ARM
  cores' ability);
- or the PL writes the scaled frame into that DDR buffer itself, over one of
  the PS–PL memory ports.

- **For:** uses only fully supported Linux paths; works with the board as it
  is today.
- **Against:** adds about a frame of delay; the first variant puts the PS in
  the video path every frame; it departs from the decided live-input design
  ([2](#2-decisions-this-research-starts-from)), so it needs your agreement.

### 6.5 Comparison

| | A: driver live mode | B: switch to live | C: own set-up | D: via memory |
|---|---|---|---|---|
| Matches decided design | Yes | Yes | Yes | No |
| Custom low-level code | None | Two register writes | Full driver sequence | None |
| Known to work on this kernel | No | No | Yes on bare metal (AMD) | Yes (console uses it) |
| Linux console still usable | No | Until switched | No | Yes |
| Effort | Low if it works | Low | High | Low–medium |

## 7. Not yet answered

None. All four are answered in
[R8](r8-video-on-the-board.md#1-question-and-short-answer):

| ID | Investigation | Answer |
|---|---|---|
| R5-I1 | Live-input signals, widths, sync polarity, clocking | [R8, 6](r8-video-on-the-board.md#6-the-live-video-signals-r5-i1): the PL makes the pixel clock and all timing; 8-bit colour at the top of each 12-bit field; the controller goes by data-enable, and sync polarity does not matter ([R8, 8.4](r8-video-on-the-board.md#84-which-signals-the-controller-uses)) |
| R5-I2 | Try Option B with a test pattern | [R8, 8](r8-video-on-the-board.md#8-switching-to-live-video-r5-i2): **it works**, with ten register writes; the driver undoes them when it re-enables the display ([R8, 9](r8-video-on-the-board.md#9-when-the-driver-steps-back-in)) |
| R5-I3 | Try Option A if B fails | Not needed, since B works; A would need a kernel driver ([R8, 7](r8-video-on-the-board.md#7-what-the-boards-driver-does-with-live-video-r5-i4)) |
| R5-I4 | The board's driver's live-mode code | [R8, 7](r8-video-on-the-board.md#7-what-the-boards-driver-does-with-live-video-r5-i4): live mode only through another kernel driver; every display enable sets the clock and timing source back |

## 8. Open questions

None. Answered (*from user*, 2026-12-19):

- Try Option B first
  ([6.2](#62-option-b-linux-sets-the-mode-we-switch-to-live)).
- Work hard to make direct display (Options A–C) work. Option D
  ([6.4](#64-option-d-go-through-memory)) is not an easy way out; it is only
  considered after A–C have really been tried.

## Appendix A. Board measurements

Taken over SSH on 2026-12-19, read-only:

- Drivers bound: `zynqmp-display` to `fd4a0000.display`, `xlnx-drm`,
  `xilinx-zynqmp-dpdma`, DisplayPort sound card/codec/PCM. Driver list also
  includes `xlnx-pl-disp` (a display driver for PL pipelines that read frames
  from memory; *documented* as not connected to this controller's live input).
- Display node clock names: `dp_apb_clk`, `dp_aud_clk`, `dp_vtc_pixel_clk_in`.
- Register reads via `/dev/mem`: `0xFD4AB070` = `0x57`,
  `0xFD4AB120` = `0x07`.
- Display state: one CRTC active, Linux console framebuffer 2560×1440, RGB565.

## Appendix B. Sources

- UG1087 register reference:
  [AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT](https://docs.amd.com/r/en-US/ug1087-zynq-ultrascale-registers/AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT-DISPLAY_PORT-Register),
  [AV_BUF_AUD_VID_CLK_SOURCE](https://docs.amd.com/r/en-US/ug1087-zynq-ultrascale-registers/AV_BUF_AUD_VID_CLK_SOURCE-DISPLAY_PORT-Register)
- AMD linux-xlnx DisplayPort binding:
  <https://github.com/Xilinx/linux-xlnx/blob/master/Documentation/devicetree/bindings/display/xlnx/xlnx,zynqmp-dpsub.yaml>
- AMD linux-xlnx driver source (master and `xlnx_rebase_v6.6`):
  `drivers/gpu/drm/xlnx/zynqmp_dpsub.c`, `zynqmp_disp.c`
- AMD `xlnx,pl-disp` binding:
  <https://github.com/Xilinx/linux-xlnx/blob/master/Documentation/devicetree/bindings/display/xlnx/xlnx%2Cpl-disp.yaml>
- Linux kernel ZynqMP DisplayPort documentation:
  <https://docs.kernel.org/7.3/gpu/zynqmp.html>
- UG1085 TRM, Live Video Interface (not yet read in detail):
  <https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm/Live-Video-Interface>
