# R4: Building and loading PL designs on the KV260 under Ubuntu

Status: research complete. Vivado is not installed yet; installing it needs
the project owner's AMD account ([R4-I1](#r4-i1-install-vivado)).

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
- [3. The workflow end to end](#3-the-workflow-end-to-end)
- [4. Building on linux-dev](#4-building-on-linux-dev)
  - [4.1 Vivado and its licence](#41-vivado-and-its-licence)
  - [4.2 Scripted projects](#42-scripted-projects)
  - [4.3 Bitstream format](#43-bitstream-format)
- [5. Loading on the KV260](#5-loading-on-the-kv260)
  - [5.1 App folders and xmutil](#51-app-folders-and-xmutil)
  - [5.2 The device-tree overlay](#52-the-device-tree-overlay)
- [6. Talking to the PL from Linux](#6-talking-to-the-pl-from-linux)
  - [6.1 Register windows](#61-register-windows)
  - [6.2 UIO and /dev/mem](#62-uio-and-devmem)
  - [6.3 Keyboard input](#63-keyboard-input)
- [7. Recovering from mistakes](#7-recovering-from-mistakes)
- [8. Not yet answered](#8-not-yet-answered)
- [9. Open questions](#9-open-questions)
- [Appendix A. Board measurements](#appendix-a-board-measurements)
- [Appendix B. Sources](#appendix-b-sources)

## 1. Question and short answer

**Question:** how do we build a PL design (the FPGA part of the chip) on
the build machine `linux-dev`, load it on the KV260 while Ubuntu is running,
and reach its registers from a Linux program?

**Short answer:**

- Build with AMD Vivado 2026.x, driven by Tcl scripts kept in the repo
  ([4](#4-building-on-linux-dev)). It is free but needs a yearly
  node-locked licence ([4.1](#41-vivado-and-its-licence)).
- The board's Ubuntu already has everything needed to load a design while
  running: copy three files into a folder and run `xmutil loadapp`
  ([5](#5-loading-on-the-kv260)). No reboot and no SD card change.
- A Linux program reaches the design's registers through UIO, which the
  board's kernel is already set up for
  ([6.2](#62-uio-and-devmem)).
- If a design hangs the board, the smart plug power-cycles it, and the SD
  card's default design comes back on boot
  ([7](#7-recovering-from-mistakes)).

## 2. Decisions this research starts from

- *From user:* the board runs the stock Ubuntu 24.04 image; Linux on the PS
  (the ARM side) runs the console daemon, which handles keyboard input and
  loading games.
- *From user:* PL hardware is written in Calyx and Filament, which compile
  to Verilog ([R2](r2-calyx-filament.md)). Vivado only sees that Verilog.
- *From user:* milestones M4 (video on board) and M5 (game on board) are
  the first to use the board. M1–M3 run only in simulation.
- *Measured:* Claude already has remote control of the board: SSH, serial
  console, smart-plug power and an HDMI/keyboard KVM.

## 3. The workflow end to end

![Building on linux-dev and loading on the KV260](img/r4-board-workflow.svg)

1. On `linux-dev`, Vivado turns our Verilog plus a small block design into a
   bitstream, and `bootgen` converts it to the `.bit.bin` format Linux
   loads ([4.3](#43-bitstream-format)).
2. A device-tree overlay source is compiled to `.dtbo`. It tells Linux
   which bitstream to load and which register windows to expose
   ([5.2](#52-the-device-tree-overlay)).
3. The `.bit.bin`, the `.dtbo` and a one-line `shell.json` are copied to
   `/lib/firmware/xilinx/pico-f8/` on the board.
4. `sudo xmutil unloadapp` then `sudo xmutil loadapp pico-f8` programs the
   PL ([5.1](#51-app-folders-and-xmutil)).
5. The console daemon opens the design's UIO device and talks to its
   registers ([6](#6-talking-to-the-pl-from-linux)).

Every step can run over SSH, so Claude can do it without the user.

## 4. Building on linux-dev

### 4.1 Vivado and its licence

- *Documented:* Vivado 2025.2 "Standard Edition" is free with no licence
  file and supports all Kria devices, including the KV260's K26.
- *Documented:* from 2026.1, the free tier needs a free, node-locked licence
  renewed every year.
- Vivado is a large download (tens of GB) and needs an AMD account to
  download. It is not installed on `linux-dev` yet.
- Vivado's install also provides `bootgen` ([4.3](#43-bitstream-format)).

*From user:* install the current 2026.x release and its free yearly
node-locked licence.

### 4.2 Scripted projects

Vivado can run with no GUI (`vivado -mode batch -source build.tcl`). A Tcl
script can create the block design (PS settings, clocks, AXI connections),
add our Verilog, and run synthesis, place-and-route and bitstream output.

*From Claude, tentative; the user agreed that generated files stay out of
git:* keep only Tcl scripts and our Verilog sources in
the repo, never Vivado project folders, so a build is one command and can be
reviewed as text ([R4-I2](#r4-i2-minimal-tcl-build)).

### 4.3 Bitstream format

- *Documented:* Vivado writes a `.bit` file. Linux's FPGA manager wants the
  same data without the `.bit` header, as a `.bit.bin`.
- `bootgen -arch zynqmp -process_bitstream bin` does that conversion.
- *Measured:* the board's own designs are stored this way
  ([Appendix A](#appendix-a-board-measurements)).

## 5. Loading on the KV260

### 5.1 App folders and xmutil

- *Measured:* each loadable design is a folder under
  `/lib/firmware/xilinx/` holding exactly three files: `<name>.bit.bin`,
  `<name>.dtbo` and `shell.json`.
- *Measured:* `shell.json` for a whole-PL design is
  `{"shell_type": "XRT_FLAT", "num_slots": "1"}`.
- *Measured:* the `dfx-mgr` service is running, and `xmutil` lists two
  designs. The board's default design, `k26-starter-kits`, is loaded at
  boot.
- To switch: `sudo xmutil unloadapp`, then `sudo xmutil loadapp pico-f8`.
  `xmutil listapps` shows which is loaded.

### 5.2 The device-tree overlay

The device tree is how Linux learns what hardware exists. An overlay adds
to it at run time. Ours needs two parts:

- *Measured, from the default design's overlay:* a fragment targeting
  `fpga_full` with `firmware-name = "<name>.bit.bin"`, plus the four PL
  reset lines `resets = <&zynqmp_reset 0x74 &zynqmp_reset 0x75 …0x77>`.
  Loading this fragment is what programs the PL.
- *From Claude, tentative:* a second fragment adding one node per register
  window, with `compatible = "generic-uio"`, its address and size, so Linux
  creates a `/dev/uioN` for it ([6.2](#62-uio-and-devmem)).

*Measured:* `dtc` (the device-tree compiler) is installed on the board, so
overlays can be compiled on either machine.

## 6. Talking to the PL from Linux

### 6.1 Register windows

- *Documented:* the PS reaches the PL through AXI master ports. The main
  one, `M_AXI_HPM0_FPD`, appears to the ARM cores at `0xA000_0000`
  (256 MB window). The exact address of each block is chosen in Vivado's
  address editor ([R4-I3](#r4-i3-confirm-pl-addresses)).
- The PL reaches DDR memory through AXI slave ports (the HP ports). That
  is how the RISC-V core in the PL would load a game image placed in memory
  by Linux. *From Claude, tentative:* M5 decides whether games load this
  way or through registers.

### 6.2 UIO and /dev/mem

- *Documented:* UIO is a Linux driver that exposes a register window as
  `/dev/uioN`. A program `mmap`s it and reads and writes registers as
  memory. It can also wait for an interrupt by reading the file.
- *Measured:* the kernel command line already has
  `uio_pdrv_genirq.of_id=generic-uio`, so any overlay node with
  `compatible = "generic-uio"` gets a UIO device. Four UIO devices exist
  today (AXI performance monitors in the PS).
- *Measured:* `/dev/mem` also works as root. R5's register reads used it.
  It is fine for experiments, but UIO is safer for the daemon because it
  only exposes our window.

*From Claude, tentative:* the console daemon uses UIO.

### 6.3 Keyboard input

- *Measured:* keyboards appear as Linux input devices
  (`/dev/input/eventN`). The KVM's keyboard is "Glinet Glinet Composite
  Device" on `event1`.
- The daemon can read key events with the standard evdev interface and
  write button bits to a PL register. Details belong to M5.

## 7. Recovering from mistakes

- A bad design can hang the AXI bus and freeze Linux (for example, reading
  an address where no block answers).
- *Measured:* `scripts/kv260-power.sh cycle` power-cycles the board through
  the smart plug. The board boots with the default design, not ours,
  because `loadapp` changes nothing on the SD card.
- The serial console (`/dev/ttyUSB1`) shows the boot log even when the
  network is down.

## 8. Not yet answered

None. All three are answered:

### R4-I1: Install Vivado

Done during M2: Vivado 2026.2 with the free BASIC licence tier
([overview, 5.3](../planning/overview.md#53-pinned-tools)).

### R4-I2: Minimal Tcl build

Done in [R8, 4](r8-video-on-the-board.md#4-building-and-loading-a-design-r4-i2):
one Tcl script builds the design in under 3 minutes, `xmutil` loads it in
0.6 seconds, and Linux reads its registers through UIO. Two things this
section did not foresee: the PS's port to the PL is 128 bits wide on this
board, and Vivado's estimate of the PL clock differs from the board's
([R8, 4.2](r8-video-on-the-board.md#42-vivados-idea-of-the-pl-clock),
[R8, 5.2](r8-video-on-the-board.md#52-the-port-is-128-bits-wide)).

### R4-I3: Confirm PL addresses

Done in [R8, 5.1](r8-video-on-the-board.md#51-the-address): our window is
at `0xA000_0000`, and the overlay's UIO node maps exactly that.

## 9. Open questions

None. Answered (*from user*, 2026-12-19):

- Vivado **2026.x** with its free yearly licence
  ([4.1](#41-vivado-and-its-licence)).
- Bitstreams and overlays are build outputs only; nothing generated is
  committed to the repo.

## Appendix A. Board measurements

Taken over SSH on 2026-12-19:

- `xmutil listapps`: `k24-starter-kits` and `k26-starter-kits`, both
  `XRT_FLAT`; `k26-starter-kits` loaded in slot 0.
- `/lib/firmware/xilinx/k26-starter-kits/`: `k26_starter_kits.bit.bin`,
  `k26_starter_kits.dtbo`, `shell.json`.
- Kernel config: `CONFIG_FPGA_MGR_ZYNQMP_FPGA=y`, `CONFIG_OF_FPGA_REGION=y`,
  `CONFIG_FPGA_BRIDGE=y`, `CONFIG_OF_OVERLAY=y`,
  `CONFIG_UIO_PDRV_GENIRQ=m`.
- Kernel command line includes `uio_pdrv_genirq.of_id=generic-uio` and
  `cma=800M`.
- `/dev/uio0`–`/dev/uio3` present, all named `axi-pmon`.
- `systemctl is-active dfx-mgr`: `active`. `dtc` at `/usr/bin/dtc`.

## Appendix B. Sources

- Kria KV260 app loading (`xmutil`, `dfx-mgr`), Kria SOM documentation:
  <https://xilinx.github.io/kria-apps-docs/>
- Ubuntu on Kria, loading custom PL designs:
  <https://xilinx-wiki.atlassian.net/wiki/spaces/A/pages/2037317633/Getting+Started+with+Certified+Ubuntu+20.04+LTS+for+Xilinx+Devices>
- AMD Vivado licensing and editions:
  <https://www.amd.com/en/products/software/adaptive-socs-and-fpgas/vivado.html>
- UG1085 Zynq UltraScale+ TRM, PS–PL AXI interfaces and address map:
  <https://docs.amd.com/r/en-US/ug1085-zynq-ultrascale-trm>
- Linux UIO documentation: <https://docs.kernel.org/driver-api/uio-howto.html>
- Linux FPGA region and overlay binding:
  <https://docs.kernel.org/devicetree/bindings/fpga/fpga-region.html>
