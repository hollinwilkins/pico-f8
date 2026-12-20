<img src="assets/icon.svg" width="64" height="64" alt="">

# pico-f8

A hardware fantasy console in the style of PICO-8 for the AMD Kria KV260:
games written in C run on a RISC-V processor in the FPGA and draw through a
graphics processor written in Calyx. See
[docs/architecture.md](docs/architecture.md) for the design and
[docs/planning/overview.md](docs/planning/overview.md) for the plan.

Done so far: the first game, *hedgehog crossing*, runs on the desktop
against a C model of the GPU (M1); the GPU in Calyx (M2) and the whole
console with its RISC-V processor (M3) pass the same game in simulation;
on the KV260 the GPU's frames reach HDMI at 60 fps (M4); and the game
runs on the board's RISC-V processor in the FPGA, playable through the
KVM's keyboard (M5, P1–P3). Next: long runs on the board (M5 P4), then
sound (M6).

## Building

Needs CMake 3.27+, Ninja, a C compiler, Python 3, and for the simulation
tests Rust (cargo) and Verilator. On Ubuntu: `sudo apt install cmake
ninja-build verilator`. On macOS: Xcode command-line tools, then `brew
install cmake ninja verilator`.

```sh
git submodule update --init
scripts/setup.sh                  # builds Calyx, downloads RISC-V GCC
cmake --workflow --preset debug   # configure, build and run the tests
```

The first configure downloads wgpu-native, GLFW and libpng. Use
`--preset release` for an optimised build in `build-release/`.

## Playing

```sh
build-debug/game/hedgehog
```

Arrow keys move; X or Z starts. Esc quits.

Useful options (all of them: `desktop/runtime.c`):

| Option | |
|---|---|
| `--record-input FILE` | save the keys pressed, to replay later |
| `--replay FILE` | play back a recording instead of reading the keyboard |
| `--record-frames FILE` | save every frame; `build-debug/tools/pf8frame png FILE <n> out.png` shows one |
| `--record-trace FILE` | save every GPU command; `build-debug/tools/pf8trace FILE` measures it |
| `--headless --frames N` | run with no window |

## On the board

The KV260 setup, building the board design and playing the recorded game
on HDMI: [docs/video-hardware.md, section 12](docs/video-hardware.md#12-setting-up-the-board).
In short, with Vivado and `aarch64-linux-gnu-gcc` installed:

```sh
cmake --build --preset debug   # the GPU's SystemVerilog and the game's trace
hw/board/build.sh fpga         # the bitstream (Vivado)
hw/board/build.sh ps           # the programs for the board's Linux
hw/board/build.sh install      # copy them to the board (ssh host "kv260")
```

Then, on the board, play (arrows move, X starts, Esc ends):

```sh
sudo xmutil loadapp pf8        # once after each restart
sudo pf8-run /usr/local/share/pf8/hedgehog.pf8
```

How it works: [docs/console-on-board.md](docs/console-on-board.md).

## Layout

| Folder | Contents |
|---|---|
| `sdk/` | The C API games use (`pf8.h`, `pf8g.h`) and the GPU command encoding |
| `refmodel/` | C reference model of the GPU, the source of truth for the hardware |
| `desktop/` | Desktop runtime: window (GLFW + WebGPU), keyboard, recording |
| `tools/` | Asset converter, frame and trace tools |
| `game/` | The hedgehog game and its assets |
| `tests/` | Unit tests and the recorded play-through |
| `hw/gpu/` | The GPU: Calyx design, SystemVerilog around it, test bench |
| `hw/console/` | The console: CV32E40P, RAMs, bus, registers, test bench |
| `hw/video/` | Scanout and the two-clock display buffer |
| `hw/board/` | The KV260 board design: registers, Vivado build, overlay |
| `hw/sim/` | Calyx designs simulated with Verilator |
| `ps/` | Programs for the board's Linux: `pf8-video`, `pf8-play` |
| `scripts/` | Setup, board, KVM and frame-check scripts |
| `third_party/` | Submodules (Calyx, CV32E40P, ...) and `hw_gutil.h` from scriblz |
| `docs/` | Architecture, API, research and planning documents |
