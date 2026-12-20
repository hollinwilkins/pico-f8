#!/bin/bash
# Build and run R7's experiments (docs/research/r7-console-cpu.md).
# Output goes to build-r7/ at the repo root. Needs scripts/setup.sh first
# (the CV32E40P submodule and the xPack RISC-V GCC).
#   hw/experiments/r7/run.sh            all experiments
#   hw/experiments/r7/run.sh exp1       one experiment
#   (exp5 and exp6 need Vivado and run only when named; exp6sim does not)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
CORE="$ROOT/third_party/cv32e40p"
OUT="$ROOT/build-r7"
GCC="$ROOT/.tools/xpack-riscv-none-elf-gcc-15.2.0-1/bin/riscv-none-elf-"
mkdir -p "$OUT"

# The core's FPU file list, with its RTL directory filled in.
sed "s|\${DESIGN_RTL_DIR}|$CORE/rtl|g" "$CORE/cv32e40p_fpu_manifest.flist" > "$OUT/fpu.f"

# core <name> [verilator args...]: build the test bench as $OUT/<name>
core() {
    local name=$1; shift
    [[ -x "$OUT/$name" ]] && return
    verilator --cc --exe --build -j 0 -O3 -Wno-fatal -Wno-lint -Wno-style \
        -Wno-MULTIDRIVEN -Wno-UNOPTFLAT -Wno-BLKANDNBLK \
        --top-module cv32e40p_top -GFPU=1 "$@" -f "${FPU_F:-$OUT/fpu.f}" \
        "$CORE/bhv/cv32e40p_sim_clock_gate.sv" "$HERE/tb.cpp" \
        --Mdir "$OUT/$name.obj" -o "../$name" > "$OUT/$name.log" 2>&1 || { tail -30 "$OUT/$name.log"; exit 1; }
}

# prog <out-stem> <cflags...> -- <sources...>: compile a program to $OUT/<stem>.bin
prog() {
    local stem=$1; shift
    local flags=()
    while [[ $1 != -- ]]; do flags+=("$1"); shift; done; shift
    "${GCC}gcc" -march=rv32imf_zicsr -mabi=ilp32f -O2 -ffp-contract=off -fno-math-errno \
        -ffunction-sections -fdata-sections -nostartfiles -T "$HERE/sw/link.ld" \
        "${flags[@]}" "$HERE/sw/crt0.S" "$@" -lm -Wl,--gc-sections -o "$OUT/$stem.elf"
    "${GCC}objcopy" -O binary "$OUT/$stem.elf" "$OUT/$stem.bin"
}

want=${1:-all}
if [[ $want == all || $want == exp1 ]]; then
    echo "== exp1: hardware divide and square root (M3-I1)"
    core tb
    prog fdiv -- "$HERE/exp1/fdiv.c"
    prog fdiv_soft -mno-fdiv -- "$HERE/exp1/fdiv.c"
    echo "-- with fdiv.s / fsqrt.s:"; "$OUT/tb" "$OUT/fdiv.bin" -c 200000 || true
    echo "-- with -mno-fdiv (software):"; "$OUT/tb" "$OUT/fdiv_soft.bin" -c 2000000 || true
    echo "-- 20 000 random divisions and square roots, core vs PC:"
    prog fdiv_many -- "$HERE/exp1/fdiv_many.c"
    "$OUT/tb" "$OUT/fdiv_many.bin" -c 5000000
    cc -O2 -ffp-contract=off -fno-math-errno -DHOST "$HERE/exp1/fdiv_many.c" -lm -o "$OUT/fdiv_many_host"
    echo "PC:"; "$OUT/fdiv_many_host"
fi

if [[ $want == all || $want == exp2 ]]; then
    echo "== exp2: stores held off by the bus (M3-I2)"
    core tb
    prog stall -- "$HERE/exp2/stall.c"
    # What the program must send: 1 000 words, then the checksum (same C on the PC).
    for g in 0 1 5 50; do
        "$OUT/tb" "$OUT/stall.bin" -g $g > "$OUT/stall_$g.txt"
        echo "-- stores held $g cycles: $(tail -2 "$OUT/stall_$g.txt" | head -1)"
        grep '^out' "$OUT/stall_$g.txt" | cut -d' ' -f2 > "$OUT/stall_$g.words"
    done
    python3 -I - "$OUT" <<'PY'
import sys
out = sys.argv[1]
want, s, buf = [], 0, [0] * 1000
for i in range(1000):
    w = (i * 2654435761) & 0xFFFFFFFF
    buf[i] = w ^ s
    want.append(w)
    s = (s + buf[i // 2]) & 0xFFFFFFFF
want.append(s)
want = [f"{w:08x}" for w in want]
for g in (0, 1, 5, 50):
    got = open(f"{out}/stall_{g}.words").read().split()
    print(f"held {g}: {len(got)} words, {'all match, in order' if got == want else 'MISMATCH'}")
PY
fi

# The game for the console bench: SDK, game, generated assets and font
# (from the debug build), and the R7 runtime.
GAME_SRC=("$HERE/exp3/console.c" "$ROOT/game/src/main.c" "$ROOT/sdk/src/pf8.c" "$ROOT/sdk/src/pf8g.c"
          "$ROOT/build-debug/game/hedgehog_assets.c" "$ROOT/build-debug/sdk/pf8_font.c")
GAME_INC=(-I"$ROOT/sdk/include" -I"$ROOT/sdk/src")
LOG="$ROOT/tests/replays/hedgehog.log"

if [[ $want == all || $want == exp3 ]]; then
    echo "== exp3: the game on the core; C library and size (M3-I3, M3-I5)"
    core tbc -CFLAGS "-DCONSOLE -I$ROOT/refmodel -I$ROOT/sdk/include" -LDFLAGS "$ROOT/build-debug/refmodel/libpf8_refmodel.a"
    prog game_newlib "${GAME_INC[@]}" -- "${GAME_SRC[@]}"
    prog game_nano "${GAME_INC[@]}" --specs=nano.specs -- "${GAME_SRC[@]}"
    prog game_nolibc "${GAME_INC[@]}" -nostdlib -- "${GAME_SRC[@]}" "$HERE/exp3/mem.c" -lgcc
    for v in newlib nano nolibc; do
        echo "-- $v: $("${GCC}size" "$OUT/game_$v.elf" | tail -1 | awk '{printf "text %d, data %d, bss %d bytes", $1, $2, $3}')"
    done
    echo "-- 120 frames of M1's play-through (no C library build):"
    bss_end=0x$("${GCC}nm" "$OUT/game_nolibc.elf" | awk '$3 == "__bss_end" {print $1}')
    "$OUT/tbc" "$OUT/game_nolibc.bin" -i "$LOG" -n 120 -w "$OUT/game120.trace" -e "$bss_end"
    head -c $(stat -c %s "$OUT/game120.trace") "$ROOT/build-debug/hw/gpu/traces/game.trace" | cmp - "$OUT/game120.trace" \
        && echo "GPU words identical to the desktop build's trace"
fi

# The core's file list with our copy of the FPU wrapper (PipeConfig
# DISTRIBUTED instead of AFTER): experiment 6.
sed "s|.*/rtl/cv32e40p_fp_wrapper.sv|$HERE/exp6/cv32e40p_fp_wrapper.sv|" "$OUT/fpu.f" > "$OUT/fpu_dist.f"

if [[ $want == all || $want == exp6sim ]]; then
    echo "== exp6sim: distributed FPU stages still compute the same (M3-I7)"
    prog fdiv_many -- "$HERE/exp1/fdiv_many.c"
    prog game_nolibc "${GAME_INC[@]}" -nostdlib -- "${GAME_SRC[@]}" "$HERE/exp3/mem.c" -lgcc
    bss_end=0x$("${GCC}nm" "$OUT/game_nolibc.elf" | awk '$3 == "__bss_end" {print $1}')
    for l in 2 3; do
        FPU_F="$OUT/fpu_dist.f" core tbd$l -GFPU_ADDMUL_LAT=$l -GFPU_OTHERS_LAT=$l \
            -CFLAGS "-DCONSOLE -I$ROOT/refmodel -I$ROOT/sdk/include" -LDFLAGS "$ROOT/build-debug/refmodel/libpf8_refmodel.a"
        echo "-- $l stages: $("$OUT/tbd$l" "$OUT/fdiv_many.bin" -i "$LOG" -c 5000000 | grep '^out' | tr '\n' ' ')"
        "$OUT/tbd$l" "$OUT/game_nolibc.bin" -i "$LOG" -n 120 -w "$OUT/game120_d$l.trace" -e "$bss_end" | grep 'CPU cycles'
        head -c $(stat -c %s "$OUT/game120_d$l.trace") "$ROOT/build-debug/hw/gpu/traces/game.trace" | cmp - "$OUT/game120_d$l.trace" \
            && echo "GPU words identical to the desktop build's trace"
    done
fi

# The Vivado experiments run only when named (they need Vivado, and exp6
# takes about 10 minutes per build). VIVADO can point at the vivado program.
VIVADO=${VIVADO:-$HOME/Xilinx/2026.2/Vivado/bin/vivado}
if [[ $want == exp5 ]]; then
    echo "== exp5: program RAM in UltraRAM (M3-I6)"
    for v in uram_infer uram_xpm; do
        mkdir -p "$OUT/$v" && (cd "$OUT/$v" && "$VIVADO" -mode batch -nojournal -log vivado.log \
            -source "$HERE/exp5/uram.tcl" -tclargs "$HERE/exp5/$v.sv" . | grep '^PF8' || true)
        echo "-- $v: $(grep -E '^\| (URAM|Block RAM Tile) ' "$OUT/$v/uram_util.txt" | awk -F'|' '{printf "%s %s; ", $2, $3}')"
    done
fi
if [[ $want == exp6 ]]; then
    echo "== exp6: CV32E40P with its FPU on the FPGA (R3-I2)"
    # FPU_ADDMUL_LAT FPU_OTHERS_LAT retime
    for cfg in "0 0 none" "1 1 none" "2 2 none" "2 2 retime"; do
        set -- $cfg
        d="$OUT/core_lat$1_$3"
        mkdir -p "$d" && (cd "$d" && "$VIVADO" -mode batch -nojournal -log vivado.log \
            -source "$HERE/exp6/core.tcl" -tclargs "$OUT/fpu.f" "$HERE/exp6/fpga_clock_gate.sv" . $1 $2 $3 > run.out 2>&1)
        echo "-- latency $1, $3: $(grep '^PF8' "$d/vivado.log" | tail -1)"
    done
    # The same with the FPU's pipeline registers spread through it.
    for l in 1 2 3; do
        d="$OUT/core_dist$l"
        mkdir -p "$d" && (cd "$d" && "$VIVADO" -mode batch -nojournal -log vivado.log \
            -source "$HERE/exp6/core.tcl" -tclargs "$OUT/fpu_dist.f" "$HERE/exp6/fpga_clock_gate.sv" . $l $l none > run.out 2>&1)
        echo "-- latency $l, distributed: $(grep '^PF8' "$d/vivado.log" | tail -1)"
    done
fi
