#!/bin/bash
# Build and run R6's experiments (docs/research/r6-gpu-building-blocks.md).
# Output goes to build-r6/ at the repo root. Needs scripts/setup.sh first.
#   hw/experiments/r6/run.sh            all experiments
#   hw/experiments/r6/run.sh exp3       one experiment
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
CALYX_ROOT="$ROOT/third_party/calyx"
OUT="$ROOT/build-r6"
mkdir -p "$OUT"

# calyx <design.py> <out-stem> [args...]: calyx-py -> .futil -> SystemVerilog
calyx() {
    local py=$1 stem=$2; shift 2
    PYTHONPATH="$CALYX_ROOT/calyx-py" python3 "$py" "$@" > "$OUT/$stem.futil"
    "$CALYX_ROOT/target/release/calyx" -l "$CALYX_ROOT" "$OUT/$stem.futil" \
        -b verilog --synthesis -p external -o "$OUT/$stem.sv" 2>/dev/null
}

# verilate <name> <tb.cpp> <sv files...>: build a test bench as $OUT/<name>
verilate() {
    local name=$1 tb=$2; shift 2
    verilator --cc --exe --build -j 0 --quiet -O3 -Wno-WIDTH -Wno-UNUSEDSIGNAL \
        -Wno-PINMISSING --top-module top --Mdir "$OUT/$name.obj" -o "../$name" \
        "$@" "$tb" > "$OUT/$name.log" 2>&1 || { cat "$OUT/$name.log"; exit 1; }
}

B="$HERE/blocks"
want=${1:-all}

if [[ $want == all || $want == exp1 ]]; then
    echo "== exp1: popping words from the FIFO (M2-I1)"
    for v in 1 2; do
        calyx "$HERE/exp1/pop.py" exp1_v$v 1000 $v
        verilate exp1_v$v "$HERE/exp1/tb.cpp" "$HERE/exp1/top.sv" "$B/pf8_fifo.sv" "$OUT/exp1_v$v.sv"
        for gap in 0 3; do echo -n "variant $v: "; "$OUT/exp1_v$v" 1000 $gap; done
    done
fi

if [[ $want == all || $want == exp2 ]]; then
    echo "== exp2: choosing between 16 commands (M2-I2)"
    for mode in chain chainwire tree; do
        for kind in static dyn; do
            calyx "$HERE/exp2/dispatch.py" exp2_${mode}_$kind $mode $kind
            verilate exp2_${mode}_$kind "$HERE/exp2/tb.cpp" "$HERE/exp2/top.sv" "$B/pf8_fifo.sv" "$OUT/exp2_${mode}_$kind.sv"
            for op in 0 15 -1; do echo -n "$mode, $kind handlers, "; "$OUT/exp2_${mode}_$kind" $op; done
        done
    done
fi

if [[ $want == all || $want == exp3 ]]; then
    echo "== exp3: cycles per pixel (M2-I2)"
    for mode in fill8 fill4 spr4; do
        calyx "$HERE/exp3/pixels.py" exp3_$mode $mode
        verilate exp3_$mode "$HERE/exp3/tb.cpp" "$HERE/exp3/top.sv" "$B/pf8_ram.sv" "$OUT/exp3_$mode.sv"
        "$OUT/exp3_$mode" $mode 0 0 64 64 8 0
        "$OUT/exp3_$mode" $mode 3 5 11 13 17 9
    done
fi

if [[ $want == all || $want == exp4 ]]; then
    echo "== exp4: tool and simulation speed by design size (M2-I3)"
    TIMEFORMAT='%R s'
    for k in 1 4 16; do
        echo "-- $k sprite loops"
        echo -n "calyx-py + Calyx: "; time calyx "$HERE/exp4/scale.py" exp4_$k $k 2000
        echo "SystemVerilog lines: $(wc -l < "$OUT/exp4_$k.sv")"
        echo -n "Verilator build: "; time verilate exp4_$k "$HERE/exp4/tb.cpp" "$HERE/exp4/top.sv" \
            "$B/pf8_fifo.sv" "$B/pf8_ram.sv" "$OUT/exp4_$k.sv"
        "$OUT/exp4_$k" $k 2000
    done
fi
