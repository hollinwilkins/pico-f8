#!/usr/bin/env bash
# Build and install the board design and the ARM side's programs
# (milestones 4 and 5). docs/video-hardware.md explains them.
#
#   hw/board/build.sh fpga      bitstream, .bit.bin and overlay in build-board/
#                               (needs `cmake --build --preset debug` first:
#                               it makes the GPU core's SystemVerilog)
#   hw/board/build.sh ps        the ARM side's programs (ps/), cross-compiled,
#                               in build-ps/
#   hw/board/build.sh install   copy them to the board: the app "pf8" for
#                               xmutil, the programs to /usr/local/bin, and
#                               to /usr/local/share/pf8 the recorded GPU trace
#                               (game.trace), the game's cart (hedgehog.pf8)
#                               and M1's recorded play (hedgehog.log)
#
# Then, on the board:
#   sudo xmutil unloadapp; sudo xmutil loadapp pf8
#   sudo pf8-video live         the screen shows the GPU's picture
#   sudo pf8-play /usr/local/share/pf8/game.trace    play the recorded game
#   sudo pf8-video restore      back to the Linux console
#   sudo pf8-run /usr/local/share/pf8/hedgehog.pf8   play the game (Esc ends it)
# The board must already be showing 1280x720 (the board setup notes in
# docs/video-hardware.md).
#
# The board is reached with ssh as $PF8_BOARD (default "kv260", an ssh
# alias). VIVADO and BOOTGEN can point at the programs.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out="$root/build-board"
ps_out="$root/build-ps"
board=${PF8_BOARD:-kv260}
xil="$HOME/Xilinx/2026.2/Vivado/bin"
vivado=${VIVADO:-$(command -v vivado || echo "$xil/vivado")}
bootgen=${BOOTGEN:-$(command -v bootgen || echo "$xil/bootgen")}
core="$root/build-debug/hw/gpu/gpu_core.sv"
flist="$root/build-debug/hw/console/cv32e40p.f"

case "${1:-}" in
fpga)
    for f in "$core" "$flist"; do
        [[ -f "$f" ]] || { echo "missing $f: run cmake --build --preset debug first" >&2; exit 1; }
    done
    mkdir -p "$out"
    cd "$out"   # Vivado writes its journal and log files where it runs
    rm -f pf8.bit
    "$vivado" -mode batch -nojournal -log vivado.log \
        -source "$here/fpga/build.tcl" -tclargs "$core" "$flist" "$root" "$out" | grep -E "^(PF8:|ERROR|CRITICAL)" || true
    [[ -f pf8.bit ]] || { echo "no bitstream: see $out/vivado.log" >&2; exit 1; }
    # The board's FPGA manager loads a .bit.bin: the bitstream without its header.
    echo "all: { pf8.bit }" > pf8.bif
    "$bootgen" -arch zynqmp -image pf8.bif -process_bitstream bin -w on > bootgen.log
    dtc -q -@ -I dts -O dtb -o pf8.dtbo "$here/fpga/pf8.dts"
    echo '{"shell_type": "XRT_FLAT", "num_slots": "1"}' > shell.json
    grep -E "^\| (CLB LUTs|CLB Registers|Block RAM Tile|URAM|DSPs)" utilization.txt || true
    ls -l pf8.bit.bin pf8.dtbo shell.json
    ;;
ps)
    cmake -S "$root/ps" -B "$ps_out" -DCMAKE_TOOLCHAIN_FILE="$root/ps/aarch64-linux.cmake" \
        -DCMAKE_BUILD_TYPE=Release > /dev/null
    cmake --build "$ps_out"
    ;;
install)
    files=()
    [[ -f "$out/pf8.bit.bin" ]] && files+=("$out/pf8.bit.bin" "$out/pf8.dtbo" "$out/shell.json")
    for p in pf8-video pf8-play pf8-run; do [[ -f "$ps_out/$p" ]] && files+=("$ps_out/$p"); done
    for f in "$root/build-debug/hw/gpu/traces/game.trace" "$root/build-debug/game/hedgehog_console.pf8" \
             "$root/tests/replays/hedgehog.log"; do
        [[ -f "$f" ]] && files+=("$f")
    done
    (( ${#files[@]} )) || { echo "nothing built yet" >&2; exit 1; }
    ssh "$board" 'rm -rf /tmp/pf8-install && mkdir /tmp/pf8-install'
    scp -q "${files[@]}" "$board:/tmp/pf8-install/"
    ssh "$board" 'set -e; cd /tmp/pf8-install
        if [ -f pf8.bit.bin ]; then
            sudo mkdir -p /lib/firmware/xilinx/pf8
            sudo mv pf8.bit.bin pf8.dtbo shell.json /lib/firmware/xilinx/pf8/
            sudo xmutil listapps | grep -w pf8
        fi
        for p in pf8-video pf8-play pf8-run; do
            if [ -f $p ]; then sudo install -m 755 $p /usr/local/bin/$p; echo "installed $p"; fi
        done
        # The game: its console cart as hedgehog.pf8, and the recorded play from M1.
        [ -f hedgehog_console.pf8 ] && mv hedgehog_console.pf8 hedgehog.pf8
        for f in game.trace hedgehog.pf8 hedgehog.log; do
            if [ -f $f ]; then sudo install -D -m 644 $f /usr/local/share/pf8/$f; echo "installed $f"; fi
        done
        cd /tmp && rm -rf /tmp/pf8-install'
    ;;
*)
    sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'
    exit 1
    ;;
esac
