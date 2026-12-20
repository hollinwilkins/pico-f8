#!/usr/bin/env bash
# Builds the whole console for the FPGA with Vivado and prints the headline
# numbers (milestone 3, P6). Needs the debug build first: it makes the GPU
# core's SystemVerilog and CV32E40P's file list.
#
#   cmake --build --preset debug && hw/console/fpga/build.sh [explore]
#
# "explore" makes placement and routing work harder at timing (build.tcl).
# Reports go to build-fpga/console/ (build-fpga/console-explore/). VIVADO can point at the vivado program.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
vivado=${VIVADO:-$(command -v vivado || echo "$HOME/Xilinx/2026.2/Vivado/bin/vivado")}
flist="$root/build-debug/hw/console/cv32e40p.f"
core="$root/build-debug/hw/gpu/gpu_core.sv"
effort=${1:-}
out="$root/build-fpga/console${effort:+-$effort}"
for f in "$flist" "$core"; do
    [[ -f "$f" ]] || { echo "missing $f: run cmake --build --preset debug first" >&2; exit 1; }
done
mkdir -p "$out"
cd "$out"   # Vivado writes its journal and log files where it runs
"$vivado" -mode batch -nojournal -log vivado.log \
    -source "$root/hw/console/fpga/build.tcl" -tclargs "$flist" "$core" "$root" "$out" $effort \
    | grep -E "^PF8:|ERROR|CRITICAL" || true
grep -E "^\| (CLB LUTs|CLB Registers|Block RAM Tile|URAM|DSPs)" "$out/utilization.txt" || true
