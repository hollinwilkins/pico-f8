"""Smoke test design for the simulation harness (milestone M1, phase P8).

Clears the 128x128 screen to one colour: writes the byte (col | col << 4)
(two pixels) to each of the screen's 8192 bytes. The screen memory is
outside the design (`is_external`), so the test bench owns it.

Run: PYTHONPATH=third_party/calyx/calyx-py python3 cls.py > cls.futil
"""
import calyx.builder as cb

SCREEN_BYTES = 128 * 128 // 2


def build():
    prog = cb.Builder()
    m = prog.component("main")
    col = m.input("col", 4)
    screen = m.seq_mem_d1("screen", 8, SCREEN_BYTES, 13, is_external=True)

    i = m.reg(14, "i")             # byte index, one bit wider than the address
    lt = m.lt(14, "lt")
    inc = m.add(14, "inc")
    pixels = m.reg(8, "pixels")  # two pixels; "byte" is a SystemVerilog keyword
    pad = m.pad(4, 8, "pad")       # col as 8 bits
    shl = m.lsh(8, "shl")          # col << 4
    orr = m.or_(8, "orr")
    addr = m.slice("addr", 14, 13)  # i as a 13-bit address

    with m.group("make_byte") as make_byte:
        pad.in_ = col
        shl.left = pad.out
        shl.right = cb.const(8, 4)
        orr.left = pad.out
        orr.right = shl.out
        pixels.in_ = orr.out
        pixels.write_en = cb.HI
        make_byte.done = pixels.done

    with m.group("init") as init:
        i.in_ = cb.const(14, 0)
        i.write_en = cb.HI
        init.done = i.done

    with m.comb_group("cond") as cond:
        lt.left = i.out
        lt.right = cb.const(14, SCREEN_BYTES)

    # One fixed one-cycle step per byte: write it and advance i together.
    with m.static_group("write_byte", 1):
        addr.in_ = i.out
        screen.addr0 = addr.out
        screen.write_data = pixels.out
        screen.write_en = cb.HI
        screen.content_en = cb.HI
        inc.left = i.out
        inc.right = cb.const(14, 1)
        i.in_ = inc.out
        i.write_en = cb.HI

    m.control += [make_byte, init, cb.while_with(cb.CellAndGroup(lt, cond), m.get_group("write_byte"))]
    return prog.program


if __name__ == "__main__":
    build().emit()
