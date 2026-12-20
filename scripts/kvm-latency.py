#!/usr/bin/env python3
"""Time a key sent through the KVM until the KVM's own picture shows it
(milestone 5, investigation M5-I4).

    scripts/kvm-latency.py [trials]             key to the KVM's picture
    scripts/kvm-latency.py --arrival [trials]   key to the board's key event

The first needs the game on the board's screen, started (sudo pf8-run,
then X), with the hedgehog on the bottom sidewalk where it starts. Each
trial sends Left or Right through the KVM (alternately, so the hedgehog
stays on the sidewalk) and polls the KVM's snapshot as fast as it answers until the sidewalk rows
change: only the hedgehog moves there; cars never do. The time printed is
from just before the key request to the end of the first snapshot request
that shows the move, so it covers: the KVM's keyboard, USB, the board
(measured on its own by pf8-run), HDMI, the KVM's capture and its JPEG
snapshot. It does not cover a browser's video stream, which has its own
buffering. Snapshots come about every 95 ms, so each time is late by up to
that much.

--arrival times only the first part: from just before the key request to
the key's event on the board (evdev's time stamp). It needs no game, and
must have none running: the keys (Q) go to whatever has the keyboard, the
login prompt normally (clear it afterwards with Ctrl-U). The two clocks are
compared over one open ssh session, to within half its round trip (a few
ms). The board is reached as $PF8_BOARD (default "kv260").

Credentials come from ~/.config/pico-f8/glkvm.env, as for scripts/kvm.sh.
"""
import io
import os
import ssl
import subprocess
import sys
import time
import urllib.request

from PIL import Image

ENV = os.environ.get("GLKVM_ENV", os.path.expanduser("~/.config/pico-f8/glkvm.env"))
cfg = dict(line.strip().split("=", 1) for line in open(ENV) if "=" in line)
HOST = cfg["GLKVM_HOST"]
HDR = {"X-KVMD-User": cfg["GLKVM_USER"], "X-KVMD-Passwd": cfg["GLKVM_PASS"]}
CTX = ssl.create_default_context()
CTX.check_hostname = False
CTX.verify_mode = ssl.CERT_NONE

# The bottom sidewalk in the 1280x720 picture (game rows 104-111 at 5x,
# plus the 40-line border): the hedgehog's starting row.
BAND = (320, 560, 960, 600)


def call(path, method="GET"):
    req = urllib.request.Request(f"https://{HOST}{path}", method=method, headers=HDR)
    with urllib.request.urlopen(req, context=CTX, timeout=10) as r:
        return r.read()


def band():
    img = Image.open(io.BytesIO(call("/api/streamer/snapshot"))).convert("L")
    return img.crop(BAND).tobytes()


def differs(a, b):
    # JPEG noise moves pixels by a few levels; the hedgehog by far more.
    return sum(1 for x, y in zip(a, b) if abs(x - y) > 40) > 50


def arrival(trials):
    board = os.environ.get("PF8_BOARD", "kv260")
    # The clock offset (board minus here), from the fastest of 50 round
    # trips over one open ssh session.
    sess = subprocess.Popen(
        ["ssh", board, "python3 -u -c \"import sys,time\nfor l in sys.stdin: print(time.time(), flush=True)\""],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    best = None
    for _ in range(50):
        a = time.time()
        sess.stdin.write("x\n")
        sess.stdin.flush()
        b = float(sess.stdout.readline())
        c = time.time()
        if best is None or c - a < best[0]:
            best = (c - a, b - (a + c) / 2)
    sess.kill()
    rtt, off = best
    # On the board: the time of each key going down on the KVM's keyboard.
    listen = subprocess.Popen(
        ["ssh", board, "sudo timeout 60 python3 -u -c \"import glob,struct\n"
         "f=open(glob.glob('/dev/input/by-id/*-event-kbd')[0],'rb')\nwhile True:\n"
         " s,us,t,c,v=struct.unpack('llHHi',f.read(24))\n if t==1 and v==1: print(s+us/1e6,flush=True)\""],
        stdout=subprocess.PIPE, text=True)
    time.sleep(3)
    sent = []
    for _ in range(trials):
        sent.append(time.time())
        call("/api/hid/events/send_key?key=KeyQ", "POST")
        time.sleep(0.3)
    d = sorted((float(listen.stdout.readline()) - off - t) * 1e3 for t in sent)
    listen.kill()
    print(f"clocks compared to within {rtt * 500:.1f} ms")
    print(f"{trials} keys, from the request to the event on the board: median {d[len(d) // 2]:.0f} ms, "
          f"{d[0]:.0f} to {d[-1]:.0f} ms")


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--arrival":
        arrival(int(sys.argv[2]) if len(sys.argv) > 2 else 15)
        return
    trials = int(sys.argv[1]) if len(sys.argv) > 1 else 10
    # The KVM's streamer runs only while a client holds its websocket open.
    ws = subprocess.Popen(
        ["curl", "-sk", "-N", "-H", f"X-KVMD-User: {HDR['X-KVMD-User']}", "-H",
         f"X-KVMD-Passwd: {HDR['X-KVMD-Passwd']}", f"wss://{HOST}/api/ws?stream=1", "-o", "/dev/null"])
    try:
        time.sleep(2)
        t = time.monotonic()
        n = 0
        while time.monotonic() - t < 2:
            band()
            n += 1
        print(f"snapshots: {n / 2:.1f} a second")
        results = []
        for i in range(trials):
            key = "ArrowLeft" if i % 2 == 0 else "ArrowRight"
            time.sleep(0.5)
            before = band()
            t0 = time.monotonic()
            call(f"/api/hid/events/send_key?key={key}", "POST")
            while True:
                now = band()
                t1 = time.monotonic()
                if differs(before, now):
                    break
                if t1 - t0 > 2:
                    t1 = None
                    break
            if t1 is None:
                print(f"trial {i}: no change seen in 2 s")
                continue
            results.append((t1 - t0) * 1e3)
            print(f"trial {i}: {results[-1]:.0f} ms")
        if results:
            results.sort()
            print(f"{len(results)} trials: median {results[len(results) // 2]:.0f} ms, "
                  f"{results[0]:.0f} to {results[-1]:.0f} ms")
    finally:
        ws.kill()


if __name__ == "__main__":
    main()
