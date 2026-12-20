# R8: Video on the board

Status: research complete. Feeds milestone M4 (video on the board), which
is designed from these results. It answers the investigations M4 carried
in from R4 and R5 ([1](#1-question-and-short-answer)).

**Provenance and status labels used in this document**

- *Measured*: seen on our KV260 (Ubuntu 24.04.2, kernel
  `6.8.0-1015-xilinx`) or in a Vivado 2026.2 build, on 2026-12-19.
- *Documented*: stated in AMD or Linux documentation or source code; source
  named.
- *From user*: decided by the project owner.
- *From Claude*: proposed or inferred by Claude; not decided until the user
  agrees.
- *Tentative*: a leaning, not yet agreed. *Open*: not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. The experiment](#3-the-experiment)
- [4. Building and loading a design (R4-I2)](#4-building-and-loading-a-design-r4-i2)
  - [4.1 The build](#41-the-build)
  - [4.2 Vivado's idea of the PL clock](#42-vivados-idea-of-the-pl-clock)
  - [4.3 Loading it](#43-loading-it)
- [5. Reaching the registers (R4-I3)](#5-reaching-the-registers-r4-i3)
  - [5.1 The address](#51-the-address)
  - [5.2 The port is 128 bits wide](#52-the-port-is-128-bits-wide)
- [6. The live video signals (R5-I1)](#6-the-live-video-signals-r5-i1)
  - [6.1 Signals](#61-signals)
  - [6.2 Pixel format](#62-pixel-format)
  - [6.3 Timing and the pixel clock](#63-timing-and-the-pixel-clock)
- [7. What the board's driver does with live video (R5-I4)](#7-what-the-boards-driver-does-with-live-video-r5-i4)
- [8. Switching to live video (R5-I2)](#8-switching-to-live-video-r5-i2)
  - [8.1 Linux at 1280×720 first](#81-linux-at-1280720-first)
  - [8.2 The register writes](#82-the-register-writes)
  - [8.3 What showed on HDMI](#83-what-showed-on-hdmi)
  - [8.4 Which signals the controller uses](#84-which-signals-the-controller-uses)
  - [8.5 Switching back](#85-switching-back)
- [9. When the driver steps back in](#9-when-the-driver-steps-back-in)
- [10. What this means for M4](#10-what-this-means-for-m4)
- [11. Open questions](#11-open-questions)
- [12. Not yet answered](#12-not-yet-answered)
- [Appendix A. Experiment details](#appendix-a-experiment-details)
- [Appendix B. Changes made to the board](#appendix-b-changes-made-to-the-board)
- [Appendix C. Sources](#appendix-c-sources)

## 1. Question and short answer

**Question:** before designing M4, can we build our own design for the
board, load it under Linux, reach its registers, and get its video onto
HDMI through the DisplayPort controller's live input? The investigations
come from the outline of
[milestone 4](../planning/milestone4.md#5-investigations):

- **R4-I2:** build the smallest useful design from a Tcl script, load it
  with `xmutil`, and read a counter in it from Linux
  ([R4](r4-kv260-workflow.md#r4-i2-minimal-tcl-build)).
- **R4-I3:** confirm the PL's address on the board
  ([R4](r4-kv260-workflow.md#r4-i3-confirm-pl-addresses)).
- **R5-I1:** the live input's signals, pixel format, sync polarity and
  clock rules ([R5](r5-dp-live-video.md#7-not-yet-answered)).
- **R5-I2:** try Option B on the board: Linux sets the display mode, then
  we switch the controller to live video from the PL
  ([R5, 6.2](r5-dp-live-video.md#62-option-b-linux-sets-the-mode-we-switch-to-live)).
- **R5-I3:** if B fails, try Option A (the driver runs live mode).
- **R5-I4:** read the board's driver source for its live-mode code.

(R4-I1, installing Vivado, was done during M2. R2-I1, R2-I2 and R3-I2, the
GPU's and core's clock speeds and sizes, were answered by M2 and M3's FPGA
builds; see [R2, 9](r2-calyx-filament.md#9-not-yet-answered) and
[R3, 8](r3-riscv-core.md#8-not-yet-answered).)

**Short answer** (*measured* unless marked):

- **Option B works.** A test pattern made in the PL shows on HDMI at
  1280×720, 60 frames a second, with the right colours, every edge pixel
  present, and a square that moves each frame
  ([8](#8-switching-to-live-video-r5-i2)). It takes ten register writes
  from a Linux program, and putting the saved values back brings the Linux
  console back. R5-I3 (Option A) is not needed.
- **A Tcl script builds the whole design in one command,** and `xmutil`
  loads it with no reboot. The design uses under 1% of the chip
  ([4](#4-building-and-loading-a-design-r4-i2)).
- **Our registers are at `0xA000_0000`, reached through UIO,** but only
  after one surprise: the PS's port to the PL is 128 bits wide on this
  board, set by the boot firmware, and our design has to match it
  ([5](#5-reaching-the-registers-r4-i3)).
- **The PL makes the pixel clock and all the timing.** 720p needs
  74.25 MHz, which one clock block (an MMCM) makes exactly from the PL's
  100 MHz clock. The controller goes by the data-enable signal; inverting
  hsync or vsync changes nothing on screen, inverting data-enable loses the
  picture ([6](#6-the-live-video-signals-r5-i1),
  [8.4](#84-which-signals-the-controller-uses)).
- **The board's driver can only run live mode for kernel drivers of PL
  video blocks,** not from the device tree alone, so Option A would mean
  writing kernel code ([7](#7-what-the-boards-driver-does-with-live-video-r5-i4)).
- **The driver does overwrite our switch when it re-enables the display:**
  after the console was blanked and unblanked, the picture came back torn.
  Writing the registers again fixed it. M4 has to watch for this
  ([9](#9-when-the-driver-steps-back-in)).

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| Video goes into the DisplayPort controller's live input at 1280×720 60 Hz; each pico-f8 pixel is 5×5, centred | Architecture draft; confirmed by user | Decided |
| Try R5's Option B first; work hard on the direct options before going through memory | From user ([R5, 8](r5-dp-live-video.md#8-open-questions)) | Decided |
| Vivado 2026.x; bitstreams and overlays are build outputs, never committed | From user ([R4, 9](r4-kv260-workflow.md#9-open-questions)) | Decided |
| Build from Tcl scripts and our own SystemVerilog, no Vivado project folders | From Claude ([R4, 4.2](r4-kv260-workflow.md#42-scripted-projects)); the user agreed generated files stay out of git | Tentative |

## 3. The experiment

One small design answers all five investigations. Its sources are in
[`hw/experiments/r8/exp1/`](../../hw/experiments/r8/exp1/), and
`hw/experiments/r8/run.sh` builds and installs it
([Appendix A](#appendix-a-experiment-details)).

![The experiment: Linux reaches r8_regs through a 128-bit PS port and a SmartConnect; an MMCM turns the 100 MHz PL clock into 74.25 MHz for r8_video, whose live video goes back into the PS DisplayPort controller and out to HDMI](img/r8-experiment.svg)

- **The PS** (the ARM side) runs Linux. Its port `M_AXI_HPM0_FPD` is how
  ARM programs reach the PL. Its DisplayPort controller drives the HDMI
  connector through a splitter chip on the carrier card
  ([R5, 3](r5-dp-live-video.md#3-how-video-reaches-hdmi-on-the-kv260)).
- **`r8_regs`** is a block of six 32-bit registers on an AXI4-Lite bus
  (the simple, one-word-at-a-time form of AMD's AXI bus). `ID` and
  `SCRATCH` prove reads and writes arrive; `COUNT` counts PL clock
  cycles; `STATUS` says whether the pixel clock is running; `FRAMES` counts
  frames sent; `CONTROL` turns the pattern on and can invert each sync
  signal ([8.4](#84-which-signals-the-controller-uses)).
- **A SmartConnect** (AMD's bus adapter block) sits between the PS port and
  our registers, converting the PS's 128-bit bus to our 32 bits
  ([5.2](#52-the-port-is-128-bits-wide)).
- **An MMCM** (one of the FPGA's clock-making blocks) turns the PL's
  100 MHz clock into the 74.25 MHz pixel clock
  ([6.3](#63-timing-and-the-pixel-clock)).
- **`r8_video`** makes 720p timing and a test pattern: PICO-8's first
  eight colours as vertical bars, a one-pixel white edge round the picture
  (to see that the first and last rows and columns arrive), and a 64×64
  white square that moves one pixel a frame (to see that the picture is
  live, not a stale copy).
- **`pf8-live`** (`live.py`) is a Python program on the board. It reads and
  writes our registers, and switches the DisplayPort controller to live
  video and back ([8.2](#82-the-register-writes)).

## 4. Building and loading a design (R4-I2)

### 4.1 The build

*Measured:* `run.sh build` runs Vivado in batch mode on one Tcl script,
[`build.tcl`](../../hw/experiments/r8/exp1/build.tcl), with no project on
disk:

1. A block design holds only what must come from AMD's IP catalogue: the
   PS block (`zynq_ultra_ps_e`), the SmartConnect, and ports for the PL
   clock, its reset, the AXI bus and the live video pins.
2. Vivado wraps the block design in a SystemVerilog-callable module, and our
   own `r8_top.sv` instantiates it next to our modules. So the top of the
   design is ours, and the block design is just a part.
3. Synthesis, placement, routing and the bitstream follow, then `bootgen`
   turns the `.bit` into the `.bit.bin` Linux loads, and `dtc` compiles the
   overlay.

*Measured:* the design uses 876 LUTs (0.75% of the chip), 877 flip-flops
and one of the four MMCMs. Timing is met with plenty to spare: 6.8 ns
on the 100 MHz clock and 10.9 ns on the pixel clock. The whole build
takes 2 minutes 33 seconds on `linux-dev`, and is repeatable: a
rebuild gave a bitstream identical, byte for byte, to the one before.

### 4.2 Vivado's idea of the PL clock

*Measured:* Vivado times the PL clock as 96.974 MHz, not 100. The PS block
works out the clock from its own default PLL settings, and they cannot make
exactly 100 MHz. On the board the clock is 100 MHz (*measured* in the
kernel's clock tree), because **loading a design from Linux programs only
the PL**: the PS's PLLs, dividers and port widths stay as the boot firmware
set them. The two can disagree silently.

That did not matter here (6.8 ns to spare), but the console has only
0.4 ns to spare at 100 MHz
([milestone 3, P6](../planning/milestone3.md#36-p6-fpga-build-check)).
Its board build must be timed at a true 10 ns: *from Claude, tentative,*
by constraining the PL clock to 10 ns in the build script, rather than
trusting the block's estimate. Section 5.2 is the same lesson in a form
that did matter.

### 4.3 Loading it

*Measured,* exactly as [R4, 5](r4-kv260-workflow.md#5-loading-on-the-kv260)
predicted:

- The app folder `/lib/firmware/xilinx/pf8r8/` holds `pf8r8.bit.bin`,
  `pf8r8.dtbo` and `shell.json`.
- `sudo xmutil unloadapp` then `sudo xmutil loadapp pf8r8` programs the PL
  in 0.6 seconds: "pf8r8: Loaded with slot_handle 0". No reboot.
- The overlay ([`pf8r8.dts`](../../hw/experiments/r8/exp1/pf8r8.dts)) has
  two parts: the `fpga_full` fragment that names the bitstream and the four
  PL resets, and an `amba` fragment adding one `generic-uio` node. The
  `amba` fragment needs its own `#address-cells` and `#size-cells` (both 2),
  or the kernel warns when the overlay loads.
- `xmutil unloadapp` puts the board's default design back.

## 5. Reaching the registers (R4-I3)

### 5.1 The address

*Measured:* Vivado's address editor puts our 64 KB window at
`0xA000_0000`, the start of `M_AXI_HPM0_FPD`'s range, as R4 expected. The
overlay's node for that address became `/dev/uio4`, named `pf8r8` (UIO
numbers 0–3 are the PS's performance monitors), and its `maps/map0`
reports address `0xa0000000`, size `0x10000`. Reading `ID` through it gives `0x50463852`
("PF8R"), and `COUNT` advances by about 100 million a second.

### 5.2 The port is 128 bits wide

The first build asked for a 32-bit port, as most examples do. *Measured:*
then only registers at addresses that are multiples of 16 worked: `ID` at
offset 0 read correctly, and the registers at offsets 4 to 12 did not.

*Measured:* the PS register `AFI_FS` (`0xFD61_5000`) reads `0xA00`: the
board's boot firmware sets `M_AXI_HPM0_FPD` and `HPM1` to 128 bits. As in
[4.2](#42-vivados-idea-of-the-pl-clock), loading a design does not change
it. *From Claude, inferred:* the PS put each 32-bit word on the lane of a
128-bit bus that its address picks, and our 32-bit design only listened to
the first lane.

The fix: build the PS block with a 128-bit port
(`PSU__MAXIGP0__DATA_WIDTH 128`) and let the SmartConnect convert to
32 bits. *Measured:* then every register reads and writes correctly.
**Every pico-f8 design on this board must use the 128-bit width.**

## 6. The live video signals (R5-I1)

### 6.1 Signals

*Documented* (UG1085, "PS-PL Signals for the Live Video Interface"), and
*measured* as the PS block's pins in Vivado:

| Signal | Direction | What it is |
|---|---|---|
| `dp_video_in_clk` | into the PS | the pixel clock for live video in and out |
| `dp_live_video_in_pixel1[35:0]` | into the PS | one pixel a clock |
| `dp_live_video_in_de` | into the PS | data enable: high while the pixel is in the picture |
| `dp_live_video_in_hsync`, `_vsync` | into the PS | line and frame syncs |
| `dp_live_gfx_pixel1_in[35:0]`, `dp_live_gfx_alpha_in[7:0]` | into the PS | a second, graphics, live input with transparency; not used |
| `dp_video_out_*`, `dp_live_video_de_out` | out of the PS | the blended picture, for designs that process it further in the PL; not used |
| `dp_video_ref_clk` | out of the PS | a 27 MHz timestamp clock, **not** a pixel clock |

*Documented:* all the live inputs are sampled on `dp_video_in_clk`, so they
must change on that clock.

### 6.2 Pixel format

*Documented* (UG1085, "Live Video Format"): each colour has a 12-bit field,
and 8-bit colour sits at the top of it: red in bits 35:28, green in 23:16,
blue in 11:4. The manual does not say what the low four bits of each field
should be; `r8_video` sends zeros. The format itself is set by a controller
register ([8.2](#82-the-register-writes)).

### 6.3 Timing and the pixel clock

*Documented* (UG1085, "Live Video/Graphics Input"): "For live video input
… the video timing must be generated in the PL." So the PL makes the
pixel clock, the syncs and data-enable, and the controller follows them.

The timing is the standard 720p60 timing (CEA-861), the same as Linux's own
1280×720 mode (*measured:* 1280 1390 1430 1650 / 720 725 730 750, both syncs
positive):

![720p timing: a line is 1280 active pixels, 110 front porch, 40 sync, 220 back porch; a frame is 720 active lines and 30 blank](img/r8-720p-timing.svg)

1650 × 750 × 60 = 74.25 million pixels a second. *Measured:* the MMCM
makes 74.25 MHz exactly from 100 MHz (multiply by 37.125, divide by 4
and by 12.5; its internal oscillator at 928.125 MHz is inside the allowed
800–1600 MHz). `STATUS` showed it locked, and over 10.19 seconds of
`COUNT` the design sent 611 frames: **59.99 a second, which is 60 to
within the one-frame resolution of the count.**

## 7. What the board's driver does with live video (R5-I4)

*Documented,* from the board's own kernel source (AMD's `zynqmp_disp.c`
in Ubuntu's `linux-xilinx` at tag `Ubuntu-xilinx-6.8.0-1015.16`):

- **Live mode comes only from another kernel driver.** The driver offers
  each video layer as an "xlnx_bridge", and switches a layer to live input
  only when a driver for a PL video block attaches to that bridge and
  enables it (`zynqmp_disp_bridge_enable`). Nothing in the device tree
  alone does it, and no user-space interface does.
- **The PL clock comes from the device tree.** If the display node lists a
  clock named `dp_live_video_in_clk`, the driver uses it as the pixel clock
  for everything, the Linux console included; otherwise it uses the PS's
  own video clock. Our board's node does not list it
  ([R5, 5](r5-dp-live-video.md#5-what-the-boards-linux-driver-does-today)).
- **Every time the driver enables the display, it sets the clock and timing
  source back** (`zynqmp_disp_enable`): clock from the PS (because no PL
  clock is listed) and timing internal (because no layer is live as far as
  it knows). The register sequence for live mode is in its functions
  `zynqmp_disp_av_buf_set_live_fmt`, `zynqmp_disp_blend_layer_coeff` and
  `zynqmp_disp_av_buf_enable_vid`, which [8.2](#82-the-register-writes)
  copies.

*From Claude:* so Option A means changing the base device tree (a reboot,
and the console would then need our PL clock running) and writing a kernel
driver for our scanout block that uses the bridge interface. That is far
more than Option B needs, and since B works, R5-I3 was not tried.

## 8. Switching to live video (R5-I2)

### 8.1 Linux at 1280×720 first

Option B lets Linux train the DisplayPort link at the mode we need, then
swaps the picture underneath. The board was showing 2560×1440 (the KVM's
preferred mode), so first Linux had to show 1280×720.

- *Measured:* asking the running display for 720p with libdrm's `modetest`
  failed both ways: the old interface returned "Function not implemented",
  and the newer one did not change the mode.
- *Measured:* the kernel argument `video=DP-1:1280x720@60` works. On this
  Ubuntu the kernel arguments come from `/etc/default/flash-kernel`
  (`LINUX_KERNEL_CMDLINE`), applied by running `flash-kernel`. After a
  reboot the console is 1280×720 and the PS video clock is 74.25 MHz
  (`dp_video_ref`: 74 249 984 Hz). It is undone by removing the argument
  and running `flash-kernel` again
  ([Appendix B](#appendix-b-changes-made-to-the-board)).

### 8.2 The register writes

`pf8-live live` makes these writes, in this order, through `/dev/mem`.
They copy what the driver does for a live layer
([7](#7-what-the-boards-driver-does-with-live-video-r5-i4)). Addresses are
in UG1087; "AV buffer" is the controller's input stage at `0xFD4A_B000`,
"blender" its mixer at `0xFD4A_A000`.

| # | Register | Value | Why |
|---|---|---|---|
| 1 | AV buffer `SRST` (+0x124) | 2 | hold the video pipeline in reset while it changes |
| 2 | AV buffer `CLK_SRC` (+0x120) | clear bits 0 and 2 | pixel clock and timing from the PL |
| 3 | AV buffer `LIVE_VID_CONFIG` (+0x224) | 1 | live video is RGB, 8 bits a colour |
| 4 | AV buffer `LIVE_VID_COMP0..2_SF` (+0x218..+0x220) | `0x10101` each | scaling factors for 8-bit colour |
| 5 | blender `LAYER0_CONTROL` (+0x18) | 2 | the video layer is RGB |
| 6 | blender `IN1CSC_COEFF0..8` (+0x44..+0x64) | identity (`0x1000` on the diagonal) | no colour conversion |
| 7 | blender `IN1CSC_OFFSET0..2` (+0x68..+0x70) | 0 | no colour offset |
| 8 | blender `GLOBAL_ALPHA` (+0x0C) | 1 | global alpha on, value 0: show video only, not the console's graphics |
| 9 | AV buffer `OUTPUT` (+0x70) | low 4 bits = `0xC` | video stream 1 = live, stream 2 (graphics) = none |
| 10 | AV buffer `SRST` | 0 | release the reset |

*Measured:* before the switch `OUTPUT` was `0x57`, `CLK_SRC` `0x7` and
`GLOBAL_ALPHA` `0x1FF`, as R5 recorded. `pf8-live` saves all the registers
it touches to a file before the first switch.

### 8.3 What showed on HDMI

*Measured,* in KVM snapshots of the HDMI output:

![KVM snapshot of the live test pattern: eight PICO-8 colour bars, a thin white edge, and a white square](img/r8-hdmi-live.jpg)

- **The picture is 1280×720**, with eight bars 160 pixels wide in the right
  order, and the white edge visible on all four sides: no row or column is
  lost.
- **It is live:** the square was at x≈290 in one snapshot and x≈1089 in a
  later one, and went on to wrap round to the left. `FRAMES` kept counting.
- **The colours are right, seen through the KVM:** black reads as about 17
  and white as about 235, the KVM's capture squeezing 0–255 into the
  16–235 "limited" range; the bars between are the PICO-8 colours squeezed
  the same way (dark green `#008751` reads as (25, 147, 88)). The Linux
  console's black reads as 17 too.
- **It stayed up:** several minutes of switching `CONTROL` bits, taking
  snapshots and reading registers, with no lost picture except when asked
  for ([8.4](#84-which-signals-the-controller-uses)).

### 8.4 Which signals the controller uses

R5-I1 asked about sync polarity, and UG1085's text does not say. `CONTROL`
can invert each signal on its way out, so we tried them. *Measured:*

| Inverted | Result |
|---|---|
| hsync | no visible change |
| vsync | no visible change |
| data-enable | the KVM reports no video; the picture comes back by itself when it is put right |

So the controller lines the picture up by data-enable, and the syncs can be
either way round. *From Claude:* the scanout block will still send the
standard positive syncs, which cost nothing and match the mode Linux set.

### 8.5 Switching back

*Measured:* `pf8-live restore` writes the saved values back, and the Linux
login console reappears at once. This works as long as the driver has not
re-enabled the display in between ([9](#9-when-the-driver-steps-back-in)).

## 9. When the driver steps back in

R5 warned that the driver does not know about our switch and could undo it.
Section [7](#7-what-the-boards-driver-does-with-live-video-r5-i4) showed
where: every display enable. We made one happen on purpose: with the
pattern live, blank and unblank the console (`echo 1`, then `echo 0`, to
`/sys/class/graphics/fb0/blank`). *Measured:*

![KVM snapshot after the driver re-enabled the display: the same bars, but shifted, cut, and with a black band across them](img/r8-hdmi-torn.jpg)

- `CLK_SRC` was back to `0x7`, PS clock and internal timing, while the
  stream select still said live. The controller was sampling our pixels
  with its own clock and timing: the picture is torn and offset.
- Running `pf8-live live` again fixed it at once.
- But `pf8-live restore` after this did **not** bring the console back:
  the screen stayed dark, even after another blank and unblank, until the
  board was rebooted. *From Claude, inferred:* the driver's re-enable
  changed state that `pf8-live` does not save.

What makes the driver re-enable the display:

- console blanking after a period with no typing: *measured* off on this
  board (`consoleblank` is 0);
- a mode change, which nothing on the board makes by itself (it runs no
  desktop);
- the monitor or KVM being unplugged and plugged back in: *not tried*
  ([R8-I1](#12-not-yet-answered)).

## 10. What this means for M4

*From Claude, tentative,* for the M4 design:

- **Option B is the video path.** No kernel or device-tree changes beyond
  the 720p kernel argument, which stays.
- **The scanout block** runs on its own 74.25 MHz clock made by an MMCM from
  the 100 MHz PL clock, makes the timing in [6.3](#63-timing-and-the-pixel-clock),
  and has to cross from the GPU's 100 MHz clock to the pixel clock for the
  display buffer.
- **A PS program owns the switch:** it switches to live when pico-f8 starts,
  checks `CLK_SRC` and `OUTPUT` regularly and writes them again if the
  driver has changed them, and puts the console back when pico-f8 stops.
- **Every board build** uses the 128-bit PS port and times the PL clock at a
  true 10 ns ([4.2](#42-vivados-idea-of-the-pl-clock),
  [5.2](#52-the-port-is-128-bits-wide)).

## 11. Open questions

None for this research. The choices it leads to are raised as M4's open
questions ([milestone 4, 6](../planning/milestone4.md#6-open-questions)).

## 12. Not yet answered

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| R8-I1 | Unplug and replug the KVM's HDMI while live; see what the driver does and whether writing the registers again recovers | A user who reconnects the monitor should get the picture back | M4, with the PS program |
| R8-I2 | Leave the picture live for hours | Only minutes were tested | M4 |
| R8-I3 | Find what the driver's re-enable changes beyond the registers `pf8-live` saves, so a restore always brings the console back | Otherwise stopping pico-f8 after a re-enable needs a reboot to see the console | M4, with the PS program |

Carried into M4 as M4-I1 to M4-I3; their answers are in
[milestone 4, 5](../planning/milestone4.md#5-investigations). In short:
R8-I3 is answered (restarting the display driver brings the console back,
without a reboot), R8-I2 is partly answered (the game ran for nearly 2 hours twice, but the board froze once, cause unknown), and R8-I1 still needs someone to pull
the cable.

## Appendix A. Experiment details

**Files** (in `hw/experiments/r8/`):

| File | What it is |
|---|---|
| `run.sh` | `build`: Vivado, bootgen and dtc into `build-r8/exp1/`; `install`: copies the app folder and `pf8-live` to the board |
| `exp1/build.tcl` | block design (PS, SmartConnect, ports), our sources, the whole build |
| `exp1/r8_top.sv` | top: PS wrapper, `r8_regs`, the MMCM, `r8_video` |
| `exp1/r8_regs.sv` | the six AXI4-Lite registers; `FRAMES` crosses from the pixel clock as a toggle |
| `exp1/r8_video.sv` | 720p timing and the test pattern |
| `exp1/pf8r8.dts` | the overlay |
| `exp1/live.py` | `pf8-live`: `regs`, `set N`, `show`, `live`, `restore` |

**Registers of `r8_regs`** (offsets from `0xA000_0000`):

| Offset | Name | Access | Meaning |
|---|---|---|---|
| 0x00 | `ID` | read | `0x50463852`, "PF8R" |
| 0x04 | `COUNT` | read | PL clock cycles since reset |
| 0x08 | `CONTROL` | read/write | bit 0 pattern on (else black); bits 1, 2, 3 invert hsync, vsync, data-enable |
| 0x0C | `STATUS` | read | bit 0: pixel clock locked |
| 0x10 | `FRAMES` | read | frames sent |
| 0x14 | `SCRATCH` | read/write | nothing; for testing writes |
| other | | read | `0xDEADBEEF` |

**Running it** (board on 1280×720 already):

```sh
hw/experiments/r8/run.sh build
hw/experiments/r8/run.sh install
ssh <board> 'sudo xmutil unloadapp; sudo xmutil loadapp pf8r8;
             sudo pf8-live set 1; sudo pf8-live live'
scripts/kvm.sh snap live.jpg
ssh <board> 'sudo pf8-live restore; sudo xmutil unloadapp'
```

## Appendix B. Changes made to the board

All *measured*, made during this research and left in place:

- `/etc/default/flash-kernel`: `LINUX_KERNEL_CMDLINE` gained
  `video=DP-1:1280x720@60`, applied with `flash-kernel`. The files it
  replaced are kept under `/root/pf8-boot-backup/` and as `*.bak` in
  `/boot/firmware/`.
- The `libdrm-tests` package (for `modetest`).
- The app folder `/lib/firmware/xilinx/pf8r8/` and `/usr/local/bin/pf8-live`.
  The board boots with its default design, as before.

## Appendix C. Sources

- UG1085 Zynq UltraScale+ TRM, Rev 2.6:
  [Live Video Interface](https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm/Live-Video-Interface),
  [Live Video Format](https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm/Live-Video-Format),
  [Live Video/Graphics Input](https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm/Live-Video/Graphics-Input),
  [DisplayPort Controller Clocking](https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm/DisplayPort-Controller-Clocking)
- UG1087 register reference, DisplayPort registers (as in
  [R5, Appendix B](r5-dp-live-video.md#appendix-b-sources))
- Ubuntu `linux-xilinx` kernel source, tag `Ubuntu-xilinx-6.8.0-1015.16`:
  `drivers/gpu/drm/xlnx/zynqmp_disp.c`, `zynqmp_disp_regs.h`,
  `zynqmp_dp.c`, `zynqmp_dpsub.c`
- Linux kernel documentation, `video=` mode argument:
  <https://docs.kernel.org/fb/modedb.html>
