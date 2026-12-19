"""M2-I2: cost per pixel of drawing loops into VRAM (our pf8_ram outside Calyx).

  pixels.py fill8   fill a rectangle, one byte per pixel
  pixels.py fill4   fill a rectangle in the 4-bit screen: read, merge, write
  pixels.py spr4    copy a rectangle of 4-bit sprite pixels to the 4-bit
                    screen, skipping colour 0 (transparent)

Inputs x0, y0, x1, y1 (exclusive), col; for spr4 also sx, sy (source).
The screen starts at 0x6000; the 4-bit layouts are 64 bytes per row, left
pixel in the low nibble. fill8 uses 128 bytes per row from 0x0000.
"""
import sys
import calyx.builder as cb



def draw_component(prog, name, MODE, ref=False):
    """Add one drawing-loop component. With ref=True its VRAM is passed in
    by the caller (shared); otherwise it is external (ports on main)."""
    m = prog.component(name)
    for name in ("x0", "y0", "x1", "y1", "sx", "sy"):
        m.input(name, 8)
    m.input("col", 4)
    this = m.this()
    vram = m.seq_mem_d1("vram", 8, 65536, 16, is_external=not ref, is_ref=ref)

    y = m.reg(9, "y")
    x = m.reg(9, "x")
    yl = m.lt(9, "yl")
    xl = m.lt(9, "xl")
    xinc = m.add(9, "xinc")
    yinc = m.add(9, "yinc")
    addr = m.add(16, "addr")         # base + row offset + column
    row = m.lsh(16, "row")
    col16 = m.pad(9, 16, "col16")
    row16 = m.pad(9, 16, "row16")
    half = m.rsh(16, "half")         # x / 2 for the 4-bit layouts
    rowcol = m.add(16, "rowcol")
    odd = m.slice("odd", 9, 1)       # x & 1
    c8 = m.pad(4, 8, "c8")
    chi = m.lsh(8, "chi")            # col << 4
    keep_lo = m.and_(8, "keep_lo")
    keep_hi = m.and_(8, "keep_hi")
    merge_lo = m.or_(8, "merge_lo")
    merge_hi = m.or_(8, "merge_hi")
    x0p = m.pad(8, 9, "x0p")
    y0p = m.pad(8, 9, "y0p")
    x1p = m.pad(8, 9, "x1p")
    y1p = m.pad(8, 9, "y1p")
    src = m.reg(4, "src")            # spr4: the sprite pixel
    # spr4 source address: (sy + y - y0) * 64 + (sx + x - x0) / 2
    sxx = m.add(9, "sxx"); sxs = m.sub(9, "sxs")
    syy = m.add(9, "syy"); sys_ = m.sub(9, "sys_")
    sxp = m.pad(8, 9, "sxp"); syp = m.pad(8, 9, "syp")
    srow16 = m.pad(9, 16, "srow16"); scol16 = m.pad(9, 16, "scol16")
    srow = m.lsh(16, "srow"); shalf = m.rsh(16, "shalf"); saddr = m.add(16, "saddr")
    sodd = m.slice("sodd", 9, 1)
    shi = m.rsh(8, "shi"); slo = m.slice("slo", 8, 4); shi4 = m.slice("shi4", 8, 4)
    src8 = m.pad(4, 8, "src8"); srchi = m.lsh(8, "srchi")
    zero = m.eq(4, "zero")

    with m.continuous:
        x0p.in_ = this.x0; y0p.in_ = this.y0; x1p.in_ = this.x1; y1p.in_ = this.y1
        sxp.in_ = this.sx; syp.in_ = this.sy

    # Screen address of (x, y)
    def screen_addr():
        col16.in_ = x.out
        row16.in_ = y.out
        row.left = row16.out
        if MODE == "fill8":
            row.right = cb.const(16, 7)
            rowcol.left = row.out
            rowcol.right = col16.out
        else:
            row.right = cb.const(16, 6)
            half.left = col16.out
            half.right = cb.const(16, 1)
            rowcol.left = row.out
            rowcol.right = half.out
        addr.left = rowcol.out
        addr.right = cb.const(16, 0x6000 if MODE != "fill8" else 0)
        return addr.out

    def merged(colour_port):
        """The byte at addr with (x & 1)'s nibble replaced by colour_port."""
        odd.in_ = x.out
        c8.in_ = colour_port
        chi.left = c8.out
        chi.right = cb.const(8, 4)
        keep_hi.left = vram.read_data
        keep_hi.right = cb.const(8, 0xF0)
        merge_lo.left = keep_hi.out
        merge_lo.right = c8.out
        keep_lo.left = vram.read_data
        keep_lo.right = cb.const(8, 0x0F)
        merge_hi.left = keep_lo.out
        merge_hi.right = chi.out
        return odd.out

    def advance_x():
        xinc.left = x.out
        xinc.right = cb.const(9, 1)
        x.in_ = xinc.out
        x.write_en = cb.HI

    groups = []
    if MODE == "fill8":
        with m.static_group("plot", 1) as plot:
            vram.addr0 = screen_addr()
            vram.write_data = c8.out
            c8.in_ = this.col
            vram.write_en = cb.HI
            vram.content_en = cb.HI
            advance_x()
        inner = plot
    elif MODE == "fill4":
        with m.static_group("rd", 1):
            vram.addr0 = screen_addr()
            vram.content_en = cb.HI
        with m.static_group("wr", 1):
            vram.addr0 = screen_addr()
            o = merged(this.col)
            vram.write_data = o @ merge_hi.out
            vram.write_data = ~o @ merge_lo.out
            vram.write_en = cb.HI
            vram.content_en = cb.HI
            advance_x()
        inner = cb.static_seq(m.get_group("rd"), m.get_group("wr"))
    else:  # spr4
        def src_addr():
            sxx.left = sxp.out; sxx.right = x.out
            sxs.left = sxx.out; sxs.right = x0p.out
            syy.left = syp.out; syy.right = y.out
            sys_.left = syy.out; sys_.right = y0p.out
            srow16.in_ = sys_.out; scol16.in_ = sxs.out
            srow.left = srow16.out; srow.right = cb.const(16, 6)
            shalf.left = scol16.out; shalf.right = cb.const(16, 1)
            saddr.left = srow.out; saddr.right = shalf.out
            return saddr.out
        with m.static_group("rd_src", 1):
            vram.addr0 = src_addr()
            vram.content_en = cb.HI
        with m.static_group("rd_dst", 1):
            # read_data holds the sprite byte this cycle: keep its nibble
            sodd.in_ = sxs.out
            src_addr()
            slo.in_ = vram.read_data
            shi.left = vram.read_data
            shi.right = cb.const(8, 4)
            shi4.in_ = shi.out
            src.in_ = sodd.out @ shi4.out
            src.in_ = ~sodd.out @ slo.out
            src.write_en = cb.HI
            vram.addr0 = screen_addr()
            vram.content_en = cb.HI
        with m.static_group("wr", 1):
            vram.addr0 = screen_addr()
            o = merged(src.out)
            zero.left = src.out
            zero.right = cb.const(4, 0)
            vram.write_data = o @ merge_hi.out
            vram.write_data = ~o @ merge_lo.out
            vram.write_en = ~zero.out @ cb.HI
            vram.content_en = ~zero.out @ cb.HI
            advance_x()
        inner = cb.static_seq(m.get_group("rd_src"), m.get_group("rd_dst"), m.get_group("wr"))

    with m.group("start_row") as start_row:
        x.in_ = x0p.out
        x.write_en = cb.HI
        start_row.done = x.done
    with m.group("next_row") as next_row:
        yinc.left = y.out
        yinc.right = cb.const(9, 1)
        y.in_ = yinc.out
        y.write_en = cb.HI
        next_row.done = y.done
    with m.group("start") as start:
        y.in_ = y0p.out
        y.write_en = cb.HI
        start.done = y.done
    with m.comb_group("xc") as xc:
        xl.left = x.out
        xl.right = x1p.out
    with m.comb_group("yc") as yc:
        yl.left = y.out
        yl.right = y1p.out

    m.control += [start, cb.while_with(cb.CellAndGroup(yl, yc),
                  [start_row, cb.while_with(cb.CellAndGroup(xl, xc), inner), next_row])]
    return m


if __name__ == "__main__":
    prog = cb.Builder()
    draw_component(prog, "main", sys.argv[1])
    prog.program.emit()
