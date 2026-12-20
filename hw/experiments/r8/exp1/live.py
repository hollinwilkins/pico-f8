#!/usr/bin/env python3
"""R8 experiment 1, on the board (as root): switch the DisplayPort
controller to the PL's live video and back (R5 Option B), and read the
experiment's registers.

    live.py show      print the controller's registers this script uses
    live.py live      save them, then switch to live video from the PL
    live.py restore   put back what `live` saved
    live.py regs      the experiment's own registers (0xA000_0000)
    live.py set N     write N to the experiment's CONTROL register

The register sequence copies what the board's own driver does when a PL
design drives its live input (zynqmp_disp.c in the board's kernel,
Ubuntu-xilinx-6.8.0-1015.16: zynqmp_disp_bridge_enable and the functions it
calls). Addresses: blender 0xFD4A_A000, audio/video buffer 0xFD4A_B000.
"""
import json, mmap, os, struct, sys

BLEND, AVBUF, PF8 = 0xFD4AA000, 0xFD4AB000, 0xA0000000
SAVE = "/tmp/pf8-live-saved.json"

# Registers this script changes: (name, block, offset).
REGS = [("V_BLEND_SET_GLOBAL_ALPHA", BLEND, 0x0C),
        ("V_BLEND_LAYER0_CONTROL", BLEND, 0x18)] + \
       [(f"V_BLEND_IN1CSC_COEFF{i}", BLEND, 0x44 + 4 * i) for i in range(9)] + \
       [(f"V_BLEND_IN1CSC_OFFSET{i}", BLEND, 0x68 + 4 * i) for i in range(3)] + \
       [("AV_BUF_OUTPUT_AUDIO_VIDEO_SELECT", AVBUF, 0x70),
        ("AV_BUF_AUD_VID_CLK_SOURCE", AVBUF, 0x120),
        ("AV_BUF_SRST_REG", AVBUF, 0x124),
        ("AV_BUF_LIVE_VID_COMP0_SF", AVBUF, 0x218),
        ("AV_BUF_LIVE_VID_COMP1_SF", AVBUF, 0x21C),
        ("AV_BUF_LIVE_VID_COMP2_SF", AVBUF, 0x220),
        ("AV_BUF_LIVE_VID_CONFIG", AVBUF, 0x224)]


class Block:
    def __init__(self, base, size=0x1000):
        self.fd = os.open("/dev/mem", os.O_RDWR | os.O_SYNC)
        self.m = mmap.mmap(self.fd, size, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=base)

    def rd(self, off):
        return struct.unpack_from("<I", self.m, off)[0]

    def wr(self, off, v):
        struct.pack_into("<I", self.m, off, v & 0xFFFFFFFF)


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "show"
    if cmd == "regs" or cmd == "set":
        pf8 = Block(PF8)
        if cmd == "set":
            pf8.wr(0x08, int(sys.argv[2], 0))
        names = ["ID", "COUNT", "CONTROL", "STATUS", "FRAMES", "SCRATCH"]
        for i, n in enumerate(names):
            print(f"{n:8} 0x{pf8.rd(4 * i):08x}")
        return
    blk = {BLEND: Block(BLEND), AVBUF: Block(AVBUF)}
    rd = lambda b, o: blk[b].rd(o)
    wr = lambda b, o, v: blk[b].wr(o, v)
    if cmd == "show":
        for n, b, o in REGS:
            print(f"{n:34} 0x{rd(b, o):08x}")
    elif cmd == "live":
        if not os.path.exists(SAVE):   # keep the first, real, saved state
            json.dump({n: rd(b, o) for n, b, o in REGS}, open(SAVE, "w"))
        wr(AVBUF, 0x124, 0x2)                          # hold the video pipe in reset
        wr(AVBUF, 0x120, rd(AVBUF, 0x120) & ~0x5)      # video clock and timing from the PL
        wr(AVBUF, 0x224, 0x1)                          # live video: RGB, 8 bits a colour
        for i in range(3):
            wr(AVBUF, 0x218 + 4 * i, 0x10101)          # 8-bit scaling factors
        wr(BLEND, 0x18, 0x2)                           # video layer is RGB
        for i in range(9):
            wr(BLEND, 0x44 + 4 * i, 0x1000 if i in (0, 4, 8) else 0)   # identity colour matrix
        for i in range(3):
            wr(BLEND, 0x68 + 4 * i, 0)
        wr(BLEND, 0x0C, 0x1)                           # global alpha on, 0: all video, no graphics
        out = rd(AVBUF, 0x70)
        wr(AVBUF, 0x70, (out & ~0xF) | (0 << 0) | (3 << 2))   # stream 1 live, stream 2 off
        wr(AVBUF, 0x124, 0x0)                          # release the reset
        print("switched to live video")
    elif cmd == "restore":
        saved = json.load(open(SAVE))
        wr(AVBUF, 0x124, 0x2)
        for n, b, o in REGS:
            if n != "AV_BUF_SRST_REG":
                wr(b, o, saved[n])
        wr(AVBUF, 0x124, saved["AV_BUF_SRST_REG"])
        os.remove(SAVE)
        print("restored")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
