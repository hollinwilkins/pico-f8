<img src="assets/icon.svg" width="64" height="64" alt="">

# pico-f8

A hardware fantasy console in the style of PICO-8 for the AMD Kria KV260:
games written in C run on a RISC-V processor in the FPGA and draw through a
graphics processor written in Calyx. See
[docs/architecture.md](docs/architecture.md) for the design and
[docs/planning/overview.md](docs/planning/overview.md) for the plan.

Milestone M1 (in progress) runs the first game, *hedgehog crossing*, on the
desktop against a C model of the GPU.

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

## Layout

| Folder | Contents |
|---|---|
| `sdk/` | The C API games use (`pf8.h`, `pf8g.h`) and the GPU command encoding |
| `refmodel/` | C reference model of the GPU, the source of truth for the hardware |
| `desktop/` | Desktop runtime: window (GLFW + WebGPU), keyboard, recording |
| `tools/` | Asset converter, frame and trace tools |
| `game/` | The hedgehog game and its assets |
| `tests/` | Unit tests and the recorded play-through |
| `hw/sim/` | Calyx designs simulated with Verilator |
| `third_party/` | Calyx (submodule) and `hw_gutil.h` from scriblz |
| `docs/` | Architecture, API, research and planning documents |
