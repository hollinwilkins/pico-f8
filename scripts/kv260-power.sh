#!/usr/bin/env bash
# Control KV260 power through the Shelly Plug US Gen4 it is plugged into.
#
#   scripts/kv260-power.sh status   # on/off, watts, volts
#   scripts/kv260-power.sh on
#   scripts/kv260-power.sh off
#   scripts/kv260-power.sh cycle [seconds]   # hard reset: off, wait (default 5s), on
#
# The plug's address comes from ~/.config/pico-f8/kv260-power.env
# (a KV260_PLUG=<ip-or-host> line, plus KV260_PLUG_PASS=<password> if the plug
# has one; the user is always "admin"). The file is kept out of the repo.
# Override the file with KV260_POWER_ENV=<path>, or either value by setting it
# in the environment.
set -euo pipefail

ENV_FILE="${KV260_POWER_ENV:-$HOME/.config/pico-f8/kv260-power.env}"
get() { [[ -r "$ENV_FILE" ]] && grep -m1 "^$1=" "$ENV_FILE" | cut -d= -f2- || true; }
PLUG="${KV260_PLUG:-$(get KV260_PLUG)}"
PASS="${KV260_PLUG_PASS:-$(get KV260_PLUG_PASS)}"
if [[ -z "$PLUG" ]]; then
  echo "no plug address: put KV260_PLUG=<ip-or-host> in $ENV_FILE" >&2
  exit 1
fi
AUTH=()
[[ -n "$PASS" ]] && AUTH=(--digest -u "admin:${PASS}")

rpc() { curl -fsS -m 5 "${AUTH[@]}" "http://${PLUG}/rpc/$1"; }

status() {
  rpc "Switch.GetStatus?id=0" | python3 -c '
import json, sys
s = json.load(sys.stdin)
state = "ON" if s["output"] else "OFF"
print("%s  %.1f W  %.1f V  %.3f A" % (state, s["apower"], s["voltage"], s["current"]))'
}

case "${1:-status}" in
  status) status ;;
  on)     rpc "Switch.Set?id=0&on=true"  >/dev/null; status ;;
  off)    rpc "Switch.Set?id=0&on=false" >/dev/null; status ;;
  cycle)
    secs="${2:-5}"
    # toggle_after makes the plug itself turn back on, so the reset completes
    # even if this script or the network goes away mid-cycle.
    rpc "Switch.Set?id=0&on=false&toggle_after=${secs}" >/dev/null
    echo "off; plug will turn back on in ${secs}s"
    sleep "$((secs + 1))"
    status
    ;;
  *) echo "usage: $0 {status|on|off|cycle [seconds]}" >&2; exit 2 ;;
esac
