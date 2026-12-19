#!/usr/bin/env bash
# Drive the KV260's HDMI screen and USB keyboard through the GL-RM10 (GLKVM)
# remote KVM, using its PiKVM kvmd API.
#
#   scripts/kvm.sh snap [out.jpg]        # screenshot of the KV260 HDMI output
#   scripts/kvm.sh type 'text'           # type text (no Enter added)
#   scripts/kvm.sh key Enter [KeyA ...]  # press keys one after another
#   scripts/kvm.sh combo ControlLeft AltLeft Delete   # press keys together
#   scripts/kvm.sh status                # video + HID status
#
# Key names are kvmd/Web key codes: Enter, Escape, Tab, Backspace, KeyA, Digit1,
# ArrowUp, F1, ControlLeft, AltLeft, ShiftLeft, MetaLeft, ...
#
# Credentials come from ~/.config/pico-f8/glkvm.env (GLKVM_HOST/USER/PASS lines,
# mode 600, kept out of the repo). Override the file with GLKVM_ENV=<path>.
set -euo pipefail

ENV_FILE="${GLKVM_ENV:-$HOME/.config/pico-f8/glkvm.env}"
get() { grep -m1 "^$1=" "$ENV_FILE" | cut -d= -f2-; }
HOST="$(get GLKVM_HOST)"
HDR=(-H "X-KVMD-User: $(get GLKVM_USER)" -H "X-KVMD-Passwd: $(get GLKVM_PASS)")
api() { curl -fsSk -m 10 "${HDR[@]}" "$@"; }

case "${1:-status}" in
  snap)
    out="${2:-kvm-snap.jpg}"
    # The streamer only runs while a client holds the websocket open.
    curl -sk -N "${HDR[@]}" "wss://${HOST}/api/ws?stream=1" -o /dev/null & ws=$!
    trap 'kill $ws 2>/dev/null || true' EXIT
    for _ in $(seq 1 15); do
      sleep 1
      if curl -sk -m 10 "${HDR[@]}" -o "$out" "https://${HOST}/api/streamer/snapshot" \
         && head -c 3 "$out" | od -An -tx1 | grep -q 'ff d8 ff'; then
        echo "$out"; exit 0
      fi
    done
    echo "no video frame (is the KV260 outputting HDMI?)" >&2; rm -f "$out"; exit 1
    ;;
  type)
    shift; api -X POST --data-binary "$*" "https://${HOST}/api/hid/print?limit=0" >/dev/null ;;
  key)
    shift
    for k in "$@"; do
      api -X POST "https://${HOST}/api/hid/events/send_key?key=${k}" >/dev/null
      sleep 0.05
    done ;;
  combo)
    shift; keys="$(IFS=,; echo "$*")"
    api -X POST "https://${HOST}/api/hid/events/send_shortcut?keys=${keys}" >/dev/null ;;
  status)
    api "https://${HOST}/api/hid" | python3 -c 'import json,sys; r=json.load(sys.stdin)["result"]; print("hid online:", r["online"], "keyboard:", r["keyboard"]["online"], "mouse:", r["mouse"]["online"])'
    api "https://${HOST}/api/streamer" | python3 -c 'import json,sys; s=json.load(sys.stdin)["result"]["streamer"]; print("streamer:", "idle (starts on snap)" if s is None else s["source"])'
    ;;
  *) echo "usage: $0 {snap [out.jpg]|type TEXT|key KEY...|combo KEY...|status}" >&2; exit 2 ;;
esac
