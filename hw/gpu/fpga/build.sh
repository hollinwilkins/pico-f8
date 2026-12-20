#!/usr/bin/env bash
# Builds the GPU for the FPGA with Vivado and prints the headline numbers.
# Needs the debug build first (it makes the Calyx core's SystemVerilog):
#
#   cmake --build --preset debug && hw/gpu/fpga/build.sh
#
# Reports go to build-fpga/gpu/. VIVADO can point at the vivado program.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
vivado=${VIVADO:-$(command -v vivado || echo "$HOME/Xilinx/2026.2/Vivado/bin/vivado")}
core="$root/build-debug/hw/gpu/gpu_core.sv"
out="$root/build-fpga/gpu"
[[ -f "$core" ]] || { echo "missing $core: run cmake --build --preset debug first" >&2; exit 1; }
mkdir -p "$out"
cd "$out"   # Vivado writes its journal and log files where it runs
"$vivado" -mode batch -nojournal -log vivado.log \
    -source "$root/hw/gpu/fpga/build.tcl" -tclargs "$core" "$root/hw/gpu/rtl" "$out" | grep -E "^PF8:|ERROR|CRITICAL" || true
grep -E "^\| (CLB LUTs|CLB Registers|Block RAM Tile|URAM|DSPs)" "$out/utilization.txt" || true
