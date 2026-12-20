#!/usr/bin/env bash
# Build and install R8's experiment (docs/research/r8-video-on-the-board.md).
#
#   hw/experiments/r8/run.sh build      bitstream, .bit.bin and overlay in build-r8/exp1/
#   hw/experiments/r8/run.sh install    copy them to the board as the app "pf8r8",
#                                       and live.py as /usr/local/bin/pf8-live
#
# Then, on the board:
#   sudo xmutil unloadapp; sudo xmutil loadapp pf8r8
#   sudo pf8-live regs        the experiment's registers (ID reads 0x50463852)
#   sudo pf8-live set 1       turn the test pattern on
#   sudo pf8-live live        switch the DisplayPort controller to the PL's video
#   sudo pf8-live restore     back to the Linux console
# The board must already be showing 1280x720 (R8 section 7).
#
# The board is reached with ssh as $PF8_BOARD (default "kv260", an ssh alias).
# VIVADO and BOOTGEN can point at the programs.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
out="$root/build-r8/exp1"
board=${PF8_BOARD:-kv260}
xil="$HOME/Xilinx/2026.2/Vivado/bin"
vivado=${VIVADO:-$(command -v vivado || echo "$xil/vivado")}
bootgen=${BOOTGEN:-$(command -v bootgen || echo "$xil/bootgen")}

case "${1:-}" in
build)
    mkdir -p "$out"
    cd "$out"   # Vivado writes its journal and log files where it runs
    "$vivado" -mode batch -nojournal -log vivado.log \
        -source "$here/exp1/build.tcl" -tclargs "$out" | grep -E "^(PF8:|ERROR|CRITICAL)" || true
    [[ -f pf8r8.bit ]] || { echo "no bitstream: see $out/vivado.log" >&2; exit 1; }
    # The board's FPGA manager loads a .bit.bin: the bitstream without its header.
    echo "all: { pf8r8.bit }" > pf8r8.bif
    "$bootgen" -arch zynqmp -image pf8r8.bif -process_bitstream bin -w on > bootgen.log
    dtc -q -@ -I dts -O dtb -o pf8r8.dtbo "$here/exp1/pf8r8.dts"
    echo '{"shell_type": "XRT_FLAT", "num_slots": "1"}' > shell.json
    ls -l pf8r8.bit.bin pf8r8.dtbo shell.json
    ;;
install)
    scp -q "$out/pf8r8.bit.bin" "$out/pf8r8.dtbo" "$out/shell.json" "$here/exp1/live.py" "$board:/tmp/"
    ssh "$board" 'set -e
        sudo mkdir -p /lib/firmware/xilinx/pf8r8
        cd /tmp && sudo mv pf8r8.bit.bin pf8r8.dtbo shell.json /lib/firmware/xilinx/pf8r8/
        sudo install -m 755 /tmp/live.py /usr/local/bin/pf8-live && rm /tmp/live.py
        sudo xmutil listapps | grep pf8r8'
    ;;
*)
    sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
    exit 1
    ;;
esac
