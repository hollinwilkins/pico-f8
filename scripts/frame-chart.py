#!/usr/bin/env python3
"""Draw the console's cycles per frame as an SVG line chart.

    scripts/frame-chart.py <stats.csv> <out.svg> [first:last:label]...

The CSV is what console_tb writes with --stats (columns frame, cycles,
cpu_run, cpu_wait_gpu, gpu_busy); console_game_full leaves it at
build-debug/hw/console/tests/console_game_full.csv. Two lines: the GPU's
busy cycles and the CPU's running cycles, each frame, on one axis.
Each first:last:label names a stretch of frames (inclusive) above the plot.
"""
import csv
import sys

W, H = 1000, 420
LEFT, RIGHT, TOP, BOTTOM = 90, 150, 62, 60
GPU, CPU = "#257de0", "#f47230"          # categorical slots 1 and 2
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"


def main():
    src, out = sys.argv[1], sys.argv[2]
    marks = [m.split(":", 2) for m in sys.argv[3:]]
    rows = list(csv.DictReader(open(src)))
    frames = [int(r["frame"]) for r in rows]
    gpu = [int(r["gpu_busy"]) for r in rows]
    cpu = [int(r["cpu_run"]) for r in rows]
    n = frames[-1] + 1
    ymax = 200_000
    assert max(gpu) <= ymax and max(cpu) <= ymax
    pw, ph = W - LEFT - RIGHT, H - TOP - BOTTOM

    def x(f):
        return LEFT + pw * f / (n - 1)

    def y(v):
        return TOP + ph * (1 - v / ymax)

    def path(vals):
        return "M" + " L".join(f"{x(f):.1f},{y(v):.1f}" for f, v in zip(frames, vals))

    s = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
         f'font-family="sans-serif" font-size="13">',
         f'<rect width="{W}" height="{H}" fill="#fff"/>',
         f'<text x="{LEFT}" y="20" font-size="15" font-weight="bold" fill="{INK}">'
         f'Cycles per frame of the road-crossing game, frames 0 to {n - 1} of M1\'s play-through</text>']
    # Stretches of frames: a bracket and a name just above the plot.
    for first, last, label in marks:
        a, b = x(int(first)), x(int(last))
        s.append(f'<path d="M{a:.1f},{TOP - 4} L{a:.1f},{TOP - 10} L{b:.1f},{TOP - 10} L{b:.1f},{TOP - 4}" '
                 f'fill="none" stroke="{INK2}"/>')
        s.append(f'<text x="{(a + b) / 2:.1f}" y="{TOP - 15}" text-anchor="middle" fill="{INK2}">{label}</text>')
    # Grid and y axis, every 50 000 cycles.
    for v in range(0, ymax + 1, 50_000):
        s.append(f'<line x1="{LEFT}" y1="{y(v):.1f}" x2="{LEFT + pw}" y2="{y(v):.1f}" stroke="{GRID}"/>')
        s.append(f'<text x="{LEFT - 8}" y="{y(v) + 4:.1f}" text-anchor="end" fill="{INK2}">{v:,}'
                 .replace(",", " ") + "</text>")
    # x axis, every 100 frames.
    s.append(f'<line x1="{LEFT}" y1="{y(0):.1f}" x2="{LEFT + pw}" y2="{y(0):.1f}" stroke="{INK2}"/>')
    for f in range(0, n, 100):
        s.append(f'<text x="{x(f):.1f}" y="{y(0) + 20:.1f}" text-anchor="middle" fill="{INK2}">{f}</text>')
    s.append(f'<text x="{LEFT + pw / 2}" y="{H - 14}" text-anchor="middle" fill="{INK2}">frame</text>')
    # The lines, and direct labels at their right ends.
    for vals, colour, label in ((gpu, GPU, "GPU busy"), (cpu, CPU, "CPU running")):
        s.append(f'<path d="{path(vals)}" fill="none" stroke="{colour}" stroke-width="2" stroke-linejoin="round"/>')
        avg = sum(vals) // len(vals)
        s.append(f'<line x1="{LEFT + pw + 8}" y1="{y(vals[-1]):.1f}" x2="{LEFT + pw + 22}" y2="{y(vals[-1]):.1f}" '
                 f'stroke="{colour}" stroke-width="2"/>')
        s.append(f'<text x="{LEFT + pw + 27}" y="{y(vals[-1]) - 2:.1f}" fill="{INK}">{label}</text>')
        s.append(f'<text x="{LEFT + pw + 27}" y="{y(vals[-1]) + 14:.1f}" fill="{INK2}">avg {avg:,}</text>'
                 .replace(",", " "))
    s.append("</svg>")
    open(out, "w").write("\n".join(s) + "\n")


if __name__ == "__main__":
    main()
