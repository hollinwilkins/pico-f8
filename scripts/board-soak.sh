#!/usr/bin/env bash
# Play the recorded game on the board over and over for a while, checking
# after every play that the last frame is on the HDMI screen
# (scripts/kvm-frame.py). One line per play; a summary at the end.
#
#   scripts/board-soak.sh [--console] <hours> [log]
#
# By default each play is M4's recorded GPU trace, sent by pf8-play (M4-I2).
# With --console, each play is the game's cart on the board's CPU, replaying
# M1's input log through pf8-run (M5-I1), and also checks that every frame
# was drawn in time.
#
# Needs the board design loaded and the programs installed
# (hw/board/build.sh install), and the KVM (scripts/kvm.sh). The board is
# reached with ssh as $PF8_BOARD (default "kv260").
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
board=${PF8_BOARD:-kv260}
console=0
[[ "${1:-}" == --console ]] && { console=1; shift; }
hours=${1:?usage: $0 [--console] <hours> [log]}
log=${2:-$root/build-board/soak.log}
ref="$root/build-debug/tests/replay_hedgehog.frames"
end=$(( $(date +%s) + $(python3 -c "print(int($hours * 3600))") ))
plays=0 bad=0
mkdir -p "$(dirname "$log")"
echo "soak: $hours h from $(date -Is)$( ((console)) && echo ', the console with pf8-run')" | tee -a "$log"
while (( $(date +%s) < end )); do
    plays=$((plays + 1))
    if ((console)); then
        # Replay the whole log, stop at its last frame and leave it on the
        # screen (--stay) for the check.
        out=$(ssh "$board" 'sudo pf8-run --replay /usr/local/share/pf8/hedgehog.log --stop 948 --hold 0.1 --stay /usr/local/share/pf8/hedgehog.pf8' 2>&1); rc=$?
        idx=$(sed -n 's/.*(index \([0-9]*\) in .*/\1/p' <<< "$out")
        rate=$(sed -n 's/.*frames in [0-9.]* s (\([0-9.]*\) a second).*/\1/p' <<< "$out")
        slow=$(sed -n 's/.*; \([0-9]*\) over 16 ms/\1/p' <<< "$out")
        check=$("$root/scripts/kvm-frame.py" --snap "$ref" "${idx:-947}" 2>/dev/null | tail -1); crc=$?
        [[ $rc -ne 0 || $crc -ne 0 || "${idx:-}" != 947 || "${slow:-1}" != 0 ]] && bad=$((bad + 1))
        echo "$(date +%T) play $plays: rc $rc, frame ${idx:-?}, ${rate:-?} fps, slow frames ${slow:-?}; hdmi: $check" | tee -a "$log"
        [[ $rc -ne 0 ]] && echo "$out" >> "$log"
        continue
    fi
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
((console)) && ssh "$board" 'sudo pf8-video restore' >/dev/null 2>&1
(( bad == 0 ))
