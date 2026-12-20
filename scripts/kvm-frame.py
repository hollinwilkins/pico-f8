#!/usr/bin/env python3
"""Check a frame on the KV260's HDMI output against the reference (milestone 4).

    scripts/kvm-frame.py <snapshot.jpg> <reference.frames> <n> [-o out-prefix]
    scripts/kvm-frame.py --snap <reference.frames> <n> [-o out-prefix]

snapshot.jpg is the KVM's picture of the screen (scripts/kvm.sh snap), 1280 x
720; with --snap the script takes one itself. reference.frames is a frame
file (tools/pf8frame's format: 128 x 128 colour indices per frame) and n the
frame in it (counted from 0) that should be on the screen.

The board design shows the 128 x 128 frame as a 640 x 640 square at (320,
40), each pixel a 5 x 5 block, black around it. What the KVM gives is not
the picture exactly:
  - it is a JPEG that keeps brightness (Y) at every pixel but colour (Cb,
    Cr) only at half resolution, and its capture softens colour further: a
    single pixel's colour is mixed with its neighbours';
  - its colours are not the board's: "limited range" (black is 16, not 0;
    R8 section 9) and a little more saturated.
So the script works in the JPEG's own Y, Cb, Cr, without converting to RGB
(which would clip), with each colour as the KVM shows it: measured from the
colour bars (`pf8-video bars`, docs/img/m4-bars-hdmi.jpg). For each block
it averages the middle 3 x 3 and compares it with the reference pixel's
colour:
  - brightness within 20 at every pixel (measured on the right frame: at
    most 12; against the frame before or after, about 145 at 30 or more
    pixels);
  - colour within 30 where the pixel and its 8 neighbours are all one
    colour (measured: at most 14), and within 100 elsewhere (measured: up
    to 82 for a lone pixel among other colours);
  - the border round the square black.

What this cannot see: the KVM keeps too little colour at a lone pixel to
name it. A few of the 16 colours have almost the same brightness (2 and 8,
9 and 11, 12 and 14 the same; 3, 4 and 5 within 12), so a lone pixel of the
wrong one of such a pair, among other colours, would pass. (Trying harder,
by predicting how the KVM mixes a pixel's colour with its neighbours',
does not help: right and wrong colours then fit equally well.) Every
pixel's exact colour is checked in simulation, which runs the same design
(hw/video, hw/board); this check shows the board does the same: the right
frame, in the right place, with the right colours.

The script also names each block's nearest colour and counts where that
differs from the reference, for information.

With -o it writes <prefix>.hdmi.frames (the nearest colours it read) for
tools/pf8frame (`pf8frame compare` or `png`).
"""
import argparse
import os
import subprocess
import sys
import tempfile

from PIL import Image

X0, Y0, SCALE, SIZE = 320, 40, 5, 128

# PICO-8's 16 colours as the KVM shows them, (Y, Cb, Cr): measured from the
# colour bars, the average of 17 x 17 pixels in the middle of each bar.
KVM_COLOURS = [
    (17, 128, 128), (55, 146, 122), (68, 138, 164), (106, 118, 71),
    (103, 109, 167), (94, 125, 131), (182, 130, 128), (224, 123, 135),
    (68, 135, 237), (163, 48, 174), (209, 40, 143), (163, 89, 32),
    (145, 177, 68), (124, 143, 131), (145, 135, 185), (197, 109, 151),
]
Y_TOLERANCE = 20
COLOUR_TOLERANCE_SAME = 30    # the pixel and its 8 neighbours one colour
COLOUR_TOLERANCE = 100
# Weight of colour against brightness when naming a block's nearest colour:
# brightness is sharp, colour is not.
COLOUR_WEIGHT = 0.05


def colour_dist(a, b):
    return ((a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2) ** 0.5


def check_frame(px, ref):
    """Compare the screen with the reference frame. Returns the nearest
    colours read, the problems found, and the number of pixels whose nearest
    colour differs from the reference (but which pass)."""
    out, problems, ambiguous = bytearray(SIZE * SIZE), [], 0
    worst_y = worst_c = 0.0
    for r in range(SIZE):
        for c in range(SIZE):
            x0, y0 = X0 + c * SCALE + 1, Y0 + r * SCALE + 1
            s = [0, 0, 0]
            for dy in range(3):
                for dx in range(3):
                    p = px[x0 + dx, y0 + dy]
                    for i in range(3):
                        s[i] += p[i]
            avg = [v / 9 for v in s]
            v = ref[r * SIZE + c]
            want = KVM_COLOURS[v]
            alone = any(ref[rr * SIZE + cc] != v for rr in range(max(r - 1, 0), min(r + 2, SIZE))
                        for cc in range(max(c - 1, 0), min(c + 2, SIZE)))
            dy_, dc = abs(avg[0] - want[0]), colour_dist(avg, want)
            worst_y, worst_c = max(worst_y, dy_), max(worst_c, dc)
            if dy_ > Y_TOLERANCE or dc > (COLOUR_TOLERANCE if alone else COLOUR_TOLERANCE_SAME):
                problems.append(f"pixel ({c}, {r}): screen (Y, Cb, Cr) {tuple(round(v) for v in avg)}, "
                                f"reference colour {ref[r * SIZE + c]} {want}")
            best = min(range(16), key=lambda i: (avg[0] - KVM_COLOURS[i][0]) ** 2
                       + COLOUR_WEIGHT * colour_dist(avg, KVM_COLOURS[i]) ** 2)
            out[r * SIZE + c] = best
            ambiguous += best != ref[r * SIZE + c]
    # The border: every 8th pixel of the black area round the square, away
    # from its soft edge.
    for y in range(0, 720, 8):
        for x in range(0, 1280, 8):
            if X0 - 4 <= x < X0 + 644 and Y0 - 4 <= y < Y0 + 644:
                continue
            if px[x, y][0] > 40:
                problems.append(f"border not black at ({x}, {y}): (Y, Cb, Cr) {px[x, y]}")
                break
    return out, problems, ambiguous, worst_y, worst_c


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--snap", action="store_true", help="take the snapshot with scripts/kvm.sh")
    ap.add_argument("args", nargs="+", help="[snapshot.jpg] reference.frames n")
    ap.add_argument("-o", dest="out", help="write <out>.hdmi.frames")
    a = ap.parse_args()
    want_args = 2 if a.snap else 3
    if len(a.args) != want_args:
        ap.error("wrong number of arguments")
    if a.snap:
        snap = tempfile.NamedTemporaryFile(suffix=".jpg", delete=False).name
        kvm = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kvm.sh")
        subprocess.run([kvm, "snap", snap], check=True, stdout=subprocess.DEVNULL)
        ref_path, n = a.args[0], int(a.args[1])
    else:
        snap, ref_path, n = a.args[0], a.args[1], int(a.args[2])

    im = Image.open(snap)
    if im.size != (1280, 720):
        sys.exit(f"{snap}: {im.size[0]} x {im.size[1]}, not 1280 x 720: is the board showing 720p?")
    im.draft("YCbCr", im.size)   # the JPEG's own channels, not RGB
    if im.mode != "YCbCr":
        sys.exit(f"{snap}: not a colour JPEG")
    with open(ref_path, "rb") as f:
        f.seek(n * SIZE * SIZE)
        ref = f.read(SIZE * SIZE)
    if len(ref) != SIZE * SIZE:
        sys.exit(f"{ref_path} has no frame {n}")
    got, problems, ambiguous, worst_y, worst_c = check_frame(im.load(), ref)
    if a.out:
        with open(a.out + ".hdmi.frames", "wb") as f:
            f.write(got)
    for p in problems[:12]:
        print(p, file=sys.stderr)
    if len(problems) > 12:
        print(f"... {len(problems)} problems in all", file=sys.stderr)
    print(f"frame {n}: {SIZE * SIZE - len(problems)} of {SIZE * SIZE} pixels match "
          f"(worst brightness {worst_y:.0f}, colour {worst_c:.0f}); nearest colour differs at {ambiguous}; "
          f"{'FAILED' if problems else 'ok'}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
