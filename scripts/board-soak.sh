#!/usr/bin/env bash
# Play the recorded game on the board over and over for a while (M4-I2),
# checking after every play that the last frame is on the HDMI screen
# (scripts/kvm-frame.py). One line per play; a summary at the end.
#
#   scripts/board-soak.sh <hours> [log]
#
# Needs the board design loaded and the programs installed
# (hw/board/build.sh install), and the KVM (scripts/kvm.sh). The board is
# reached with ssh as $PF8_BOARD (default "kv260").
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
board=${PF8_BOARD:-kv260}
hours=${1:?usage: $0 <hours> [log]}
log=${2:-$root/build-board/soak.log}
ref="$root/build-debug/tests/replay_hedgehog.frames"
end=$(( $(date +%s) + $(python3 -c "print(int($hours * 3600))") ))
plays=0 bad=0
mkdir -p "$(dirname "$log")"
echo "soak: $hours h from $(date -Is)" | tee -a "$log"
while (( $(date +%s) < end )); do
    plays=$((plays + 1))
    out=$(ssh "$board" 'sudo pf8-play /usr/local/share/pf8/game.trace' 2>&1); rc=$?
    late=$(sed -n 's/^late frames: \([0-9]*\).*/\1/p' <<< "$out")
    rate=$(sed -n 's/.*, \([0-9.]*\) game frames a second/\1/p' <<< "$out")
    drop=$(sed -n 's/.*words dropped \([0-9]*\)/\1/p' <<< "$out")
    check=$("$root/scripts/kvm-frame.py" --snap "$ref" 947 2>/dev/null | tail -1); crc=$?
    [[ $rc -ne 0 || $crc -ne 0 ]] && bad=$((bad + 1))
    echo "$(date +%T) play $plays: rc $rc, late ${late:-?}, ${rate:-?} fps, dropped ${drop:-?}; hdmi: $check" | tee -a "$log"
    [[ $rc -ne 0 ]] && echo "$out" >> "$log"
done
echo "soak: $plays plays, $bad with a problem, until $(date -Is)" | tee -a "$log"
(( bad == 0 ))
