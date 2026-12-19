#!/usr/bin/env bash
# Control KV260 power through the Shelly Plug US Gen4 it is plugged into.
#
#   scripts/kv260-power.sh status   # on/off, watts, volts
#   scripts/kv260-power.sh on
#   scripts/kv260-power.sh off
#   scripts/kv260-power.sh cycle [seconds]   # hard reset: off, wait (default 5s), on
#
# Override the plug address with KV260_PLUG=<ip-or-host>.
# If the plug has a password, set KV260_PLUG_PASS (user is always "admin").
set -euo pipefail

PLUG="${KV260_PLUG:-192.168.0.116}"
AUTH=()
[[ -n "${KV260_PLUG_PASS:-}" ]] && AUTH=(--digest -u "admin:${KV260_PLUG_PASS}")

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
