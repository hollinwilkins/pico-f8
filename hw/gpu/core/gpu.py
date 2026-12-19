"""The pico-f8 GPU core, written in Python with calyx-py.

Running this file prints a Calyx program; the build compiles it to
SystemVerilog. docs/gpu-hardware.md explains it for a first-time reader;
docs/planning/milestone2.md has the design.

The core is one Calyx component, `main`, that runs forever:

    read a header word -> check it -> read its argument words
    -> run the command -> throw away any words it did not use -> repeat

Outside the core (in hw/gpu/rtl/pf8_gpu.sv) are the command FIFO, VRAM and
the display buffer. The core reaches them through ports.
"""
import pathlib
import sys

import calyx.builder as cb

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from pf8cmd import ARGS, CONST, OP  # noqa: E402

SCREEN_BASE = CONST["SCREEN_BASE"]          # 0x6000
SCREEN_BYTES = CONST["SCREEN_W"] * CONST["SCREEN_H"] // 2   # 8 192: two pixels a byte

# A palette is 16 four-bit entries in one 64-bit register: entry i is bits
# 4i..4i+3. "Colour i stays colour i" is therefore 0xFEDCBA9876543210.
IDENTITY_PALETTE = sum(i << (4 * i) for i in range(16))


def build():
    prog = cb.Builder()
    m = prog.component("main")
    this = m.this()

    # ---- ports ------------------------------------------------------------
    # The command FIFO (first-word fall-through, see pf8_fifo.sv).
    m.input("cmd_valid", 1)    # the FIFO has a word
    m.input("cmd_data", 32)    # the oldest word
    m.output("cmd_pop", 1)     # take it
    # The read-back FIFO, for VRAM_READ's words.
    m.input("rb_full", 1)      # no room: wait
    m.output("rb_push", 1)     # put rb_word in it
    m.output("rb_word", 32)
    # Status for the outside world.
    m.output("idle", 1)        # waiting for a command with the FIFO empty
    m.output("flips", 32)      # frames finished
    m.output("errors", 32)     # malformed commands skipped
    m.output("disp_pal", 64)   # palette of the frame in the display buffer
    # Memories outside the core; "external" turns them into ports.
    vram = m.seq_mem_d1("vram", 8, 65536, 16, is_external=True)
    disp = m.seq_mem_d1("disp", 8, SCREEN_BYTES, 13, is_external=True)

    # ---- the command being run ------------------------------------------------
    hdr = m.reg(32, "hdr")
    opcode = m.bit_slice("opcode", 32, 24, 31, 8)
    count = m.bit_slice("count", 32, 16, 23, 8)   # argument words that follow
    colour = m.bit_slice("colour", 32, 0, 3, 4)   # CLS's colour (flags 3:0)
    args = [m.reg(32, f"a{k}") for k in range(3)]
    idx = m.reg(8, "idx")      # next argument register to fill
    left = m.reg(8, "left")    # argument words not yet taken from the FIFO
    with m.continuous:
        opcode.in_ = hdr.out
        count.in_ = hdr.out
        colour.in_ = hdr.out

    # ---- draw state (docs/planning/milestone2.md, 4.3) -------------------------
    cam_x = m.reg(16, "cam_x")
    cam_y = m.reg(16, "cam_y")
    pen = m.reg(4, "pen")
    draw_pal = m.reg(64, "draw_pal")
    screen_pal = m.reg(64, "screen_pal")
    transparent = m.reg(16, "transparent")
    disp_pal = m.reg(64, "disp_pal_r")
    flips = m.reg(32, "flips_r")
    errors = m.reg(32, "errors_r")
    with m.continuous:
        this.disp_pal = disp_pal.out
        this.flips = flips.out
        this.errors = errors.out

    # ---- is the header well formed? ----------------------------------------------
    # One comparator per opcode, computed all the time from the header. They
    # are plain wires, which keeps choosing a command cheap (R6, section 6).
    is_op = {}
    for name, code in OP.items():
        e = m.eq(8, f"is_{name.lower()}")
        with m.continuous:
            e.left = opcode.out
            e.right = cb.const(8, code)
        is_op[name] = e.out
    count_is = {}
    for n in range(4):
        e = m.eq(8, f"count_is_{n}")
        with m.continuous:
            e.left = count.out
            e.right = cb.const(8, n)
        count_is[n] = e.out
    count_ge_2 = m.ge(8, "count_ge_2")
    with m.continuous:
        count_ge_2.left = count.out
        count_ge_2.right = cb.const(8, 2)

    # ok = the opcode is known and has the right number of argument words.
    ok = m.wire("ok", 1)
    guard = is_op["VRAM_WRITE"] & count_ge_2.out
    for name, n in ARGS.items():
        guard = guard | (is_op[name] & count_is[n])
    with m.continuous:
        ok.in_ = guard @ cb.HI

    # How many argument words go into the a0..a2 registers: all of them,
    # except for VRAM_WRITE, whose data words its own loop takes (P3).
    to_read = m.wire("to_read", 8)
    with m.continuous:
        to_read.in_ = is_op["VRAM_WRITE"] @ cb.const(8, 2)
        to_read.in_ = ~is_op["VRAM_WRITE"] @ count.out

    # ---- reading words from the FIFO ----------------------------------------------
    # Each of these groups waits while the FIFO is empty (cmd_valid low):
    # nothing is written, so the register's done never comes. The cycle a
    # word is there, it is stored and popped together (R6, section 5).
    with m.group("read_header") as read_header:
        hdr.in_ = this.cmd_data
        hdr.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        this.idle = ~this.cmd_valid @ cb.HI
        read_header.done = hdr.done

    with m.group("start_args") as start_args:
        idx.in_ = cb.const(8, 0)
        idx.write_en = cb.HI
        left.in_ = count.out
        left.write_en = cb.HI
        start_args.done = left.done

    idx_is = []
    for k in range(3):
        e = m.eq(8, f"idx_is_{k}")
        with m.continuous:
            e.left = idx.out
            e.right = cb.const(8, k)
        idx_is.append(e.out)
    idx_next = m.add(8, "idx_next")
    left_next = m.sub(8, "left_next")
    with m.continuous:
        idx_next.left = idx.out
        idx_next.right = cb.const(8, 1)
        left_next.left = left.out
        left_next.right = cb.const(8, 1)

    with m.group("read_arg") as read_arg:
        for k in range(3):
            args[k].in_ = this.cmd_data
            args[k].write_en = (this.cmd_valid & idx_is[k]) @ cb.HI
        idx.in_ = idx_next.out
        idx.write_en = this.cmd_valid
        left.in_ = left_next.out
        left.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        read_arg.done = idx.done

    # Throw away a word the command did not use.
    with m.group("drop_word") as drop_word:
        left.in_ = left_next.out
        left.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        drop_word.done = left.done

    more_args = m.lt(8, "more_args")
    with m.comb_group("more_args_cond") as more_args_cond:
        more_args.left = idx.out
        more_args.right = to_read.out
    words_left = m.neq(8, "words_left")
    with m.comb_group("words_left_cond") as words_left_cond:
        words_left.left = left.out
        words_left.right = cb.const(8, 0)

    errors_next = m.add(32, "errors_next")
    with m.group("count_error") as count_error:
        errors_next.left = errors.out
        errors_next.right = cb.const(32, 1)
        errors.in_ = errors_next.out
        errors.write_en = cb.HI
        count_error.done = errors.done

    # ---- RESET: the draw state back to its start ---------------------------------
    with m.group("reset_state") as reset_state:
        cam_x.in_ = cb.const(16, 0)
        cam_x.write_en = cb.HI
        cam_y.in_ = cb.const(16, 0)
        cam_y.write_en = cb.HI
        pen.in_ = cb.const(4, 6)                 # R1-U4
        pen.write_en = cb.HI
        draw_pal.in_ = cb.const(64, IDENTITY_PALETTE)
        draw_pal.write_en = cb.HI
        screen_pal.in_ = cb.const(64, IDENTITY_PALETTE)
        screen_pal.write_en = cb.HI
        transparent.in_ = cb.const(16, 0x8000)   # only colour 0 (R1-U5)
        transparent.write_en = cb.HI
        reset_state.done = pen.done

    # At power-on the display palette also starts as "colour i is colour i".
    # (Registers power on as 0, so the core sets these itself.)
    with m.group("power_on") as power_on:
        disp_pal.in_ = cb.const(64, IDENTITY_PALETTE)
        disp_pal.write_en = cb.HI
        power_on.done = disp_pal.done

    # ---- CLS and FLIP: loops over the screen's 8 192 bytes ------------------------
    i = m.reg(14, "i")                 # byte number, 0..8191
    i_next = m.add(14, "i_next")
    i_wide = m.pad(14, 16, "i_wide")
    screen_addr = m.add(16, "screen_addr")
    disp_addr = m.slice("disp_addr", 14, 13)
    with m.continuous:
        i_next.left = i.out
        i_next.right = cb.const(14, 1)
        i_wide.in_ = i.out
        screen_addr.left = i_wide.out
        screen_addr.right = cb.const(16, SCREEN_BASE)
        disp_addr.in_ = i.out

    with m.group("start_screen_loop") as start_screen_loop:
        i.in_ = cb.const(14, 0)
        i.write_en = cb.HI
        start_screen_loop.done = i.done
    in_screen = m.lt(14, "in_screen")
    with m.comb_group("in_screen_cond") as in_screen_cond:
        in_screen.left = i.out
        in_screen.right = cb.const(14, SCREEN_BYTES)

    # CLS: the colour in both halves of a byte, written to every screen byte.
    fill = m.reg(8, "fill")
    colour8 = m.pad(4, 8, "colour8")
    colour_hi = m.lsh(8, "colour_hi")
    fill_byte = m.or_(8, "fill_byte")
    with m.group("make_fill") as make_fill:
        colour8.in_ = colour.out
        colour_hi.left = colour8.out
        colour_hi.right = cb.const(8, 4)
        fill_byte.left = colour8.out
        fill_byte.right = colour_hi.out
        fill.in_ = fill_byte.out
        fill.write_en = cb.HI
        make_fill.done = fill.done
    with m.static_group("cls_write", 1):     # one byte per cycle
        vram.addr0 = screen_addr.out
        vram.write_data = fill.out
        vram.write_en = cb.HI
        vram.content_en = cb.HI
        i.in_ = i_next.out
        i.write_en = cb.HI
    cls = [make_fill, start_screen_loop,
           cb.while_with(cb.CellAndGroup(in_screen, in_screen_cond), m.get_group("cls_write"))]

    # FLIP: copy each screen byte to the display buffer (read it in one
    # cycle, write it in the next), then the screen palette, then count it.
    with m.static_group("flip_read", 1):
        vram.addr0 = screen_addr.out
        vram.content_en = cb.HI
    with m.static_group("flip_write", 1):
        disp.addr0 = disp_addr.out
        disp.write_data = vram.read_data
        disp.write_en = cb.HI
        disp.content_en = cb.HI
        i.in_ = i_next.out
        i.write_en = cb.HI
    flips_next = m.add(32, "flips_next")
    with m.group("flip_done") as flip_done:
        disp_pal.in_ = screen_pal.out
        disp_pal.write_en = cb.HI
        flips_next.left = flips.out
        flips_next.right = cb.const(32, 1)
        flips.in_ = flips_next.out
        flips.write_en = cb.HI
        flip_done.done = flips.done
    flip = [start_screen_loop,
            cb.while_with(cb.CellAndGroup(in_screen, in_screen_cond),
                          cb.static_seq(m.get_group("flip_read"), m.get_group("flip_write"))),
            flip_done]

    # ---- small helpers for always-on logic --------------------------------------------
    # Each makes one cell, wires its inputs with continuous assignments, and
    # returns its output, so the logic below reads like expressions.
    def op2(kind, width, name, left, right):
        cell = m.logic("xor", width, name) if kind == "xor" else getattr(m, kind)(width, name)
        with m.continuous:
            cell.left = left
            cell.right = right
        return cell.out

    def bits(name, src, src_width, lo, hi):
        cell = m.bit_slice(name, src_width, lo, hi, hi - lo + 1)
        with m.continuous:
            cell.in_ = src
        return cell.out

    def pad(name, src, src_width, width):
        cell = m.pad(src_width, width, name)
        with m.continuous:
            cell.in_ = src
        return cell.out

    def cat(name, hi, hi_width, lo, lo_width):  # {hi, lo}
        cell = m.cat(hi_width, lo_width, name)
        with m.continuous:
            cell.left = hi
            cell.right = lo
        return cell.out

    def not_(name, src, width):
        cell = m.not_(width, name)
        with m.continuous:
            cell.in_ = src
        return cell.out

    # The header's flag fields.
    c1 = bits("pal_c1", hdr.out, 32, 4, 7)          # PAL: the new colour
    pal_screen = bits("pal_which", hdr.out, 32, 8, 8)  # PAL: 1 = screen palette
    flags = bits("flags", hdr.out, 32, 0, 15)       # PALT: the mask

    # ---- draw-state commands (P2) ----------------------------------------------------
    with m.group("set_camera") as set_camera:
        cam_x.in_ = bits("a0_x", args[0].out, 32, 0, 15)
        cam_x.write_en = cb.HI
        cam_y.in_ = bits("a0_y", args[0].out, 32, 16, 31)
        cam_y.write_en = cb.HI
        set_camera.done = cam_y.done

    with m.group("set_color") as set_color:
        pen.in_ = colour.out
        pen.write_en = cb.HI
        set_color.done = pen.done

    # PAL: entry c0 of a palette becomes c1. In one 64-bit register that is
    #   pal & ~(0xF << 4*c0) | (c1 << 4*c0)
    def nibble_shift(name, nib):   # 4 * nib, as a 64-bit shift amount
        return pad(f"{name}_wide", cat(f"{name}_x4", nib, 4, cb.const(2, 0), 2), 6, 64)

    c0_shift = nibble_shift("c0_shift", colour.out)
    pal_hole = not_("pal_hole", op2("lsh", 64, "pal_mask", cb.const(64, 0xF), c0_shift), 64)
    pal_new_entry = op2("lsh", 64, "pal_entry", pad("c1_wide", c1, 4, 64), c0_shift)

    def pal_update(target, name):
        kept = op2("and_", 64, f"{name}_kept", target.out, pal_hole)
        new = op2("or_", 64, f"{name}_new", kept, pal_new_entry)
        with m.group(f"set_{name}") as g:
            target.in_ = new
            target.write_en = cb.HI
            g.done = target.done
        return g

    set_pal = cb.if_(pal_screen, pal_update(screen_pal, "screen_pal"),
                     pal_update(draw_pal, "draw_pal"))

    with m.group("pal_reset") as pal_reset:
        draw_pal.in_ = cb.const(64, IDENTITY_PALETTE)
        draw_pal.write_en = cb.HI
        screen_pal.in_ = cb.const(64, IDENTITY_PALETTE)
        screen_pal.write_en = cb.HI
        transparent.in_ = cb.const(16, 0x8000)
        transparent.write_en = cb.HI
        pal_reset.done = draw_pal.done

    with m.group("set_palt") as set_palt:
        transparent.in_ = flags
        transparent.write_en = cb.HI
        set_palt.done = transparent.done

    # ---- the walker: one drawing loop for every shape (P2: RECT, RECTFILL) ---------
    #
    # Positions are 18-bit unsigned numbers in "offset" form, so that every
    # comparison is a plain unsigned one:
    #   - a signed 16-bit coordinate c becomes c ^ 0x8000 (0..65535, order kept);
    #   - a screen position s (coordinate minus camera) becomes s + 0x10000.
    # The screen's columns 0..127 are then 0x10000..0x1007F, and a position
    # is never negative: the smallest is 0 - 65535 + 0x10000 = 1.
    ON_SCREEN_LO, ON_SCREEN_HI = 0x10000, 0x10000 + 127

    def offset(name, coord16):
        return pad(f"{name}_18", op2("xor", 16, f"{name}_ob", coord16, cb.const(16, 0x8000)), 16, 18)

    # 0x10000 - camera, so position = offset(coordinate) + this.
    cam_x_bias = op2("sub", 18, "cam_x_bias", cb.const(18, 0x10000), offset("cam_x", cam_x.out))
    cam_y_bias = op2("sub", 18, "cam_y_bias", cb.const(18, 0x10000), offset("cam_y", cam_y.out))

    def screen_pos(name, coord16, bias):
        return op2("add", 18, name, offset(name, coord16), bias)

    # The rectangle's corners as screen positions.
    rx0 = screen_pos("rx0", bits("a0_lo", args[0].out, 32, 0, 15), cam_x_bias)
    ry0 = screen_pos("ry0", bits("a0_hi", args[0].out, 32, 16, 31), cam_y_bias)
    rx1 = screen_pos("rx1", bits("a1_lo", args[1].out, 32, 0, 15), cam_x_bias)
    ry1 = screen_pos("ry1", bits("a1_hi", args[1].out, 32, 16, 31), cam_y_bias)
    x_swap = op2("lt", 18, "x_swap", rx1, rx0)     # reversed corners (R1-U2)
    y_swap = op2("lt", 18, "y_swap", ry1, ry0)

    # The job: the rectangle's edges, inclusive, as screen positions.
    ex0, ex1 = m.reg(18, "ex0"), m.reg(18, "ex1")
    ey0, ey1 = m.reg(18, "ey0"), m.reg(18, "ey1")
    with m.group("rect_job") as rect_job:
        ex0.in_ = ~x_swap @ rx0
        ex0.in_ = x_swap @ rx1
        ex1.in_ = ~x_swap @ rx1
        ex1.in_ = x_swap @ rx0
        ey0.in_ = ~y_swap @ ry0
        ey0.in_ = y_swap @ ry1
        ey1.in_ = ~y_swap @ ry1
        ey1.in_ = y_swap @ ry0
        for r in (ex0, ex1, ey0, ey1):
            r.write_en = cb.HI
        rect_job.done = ex0.done

    # Which part of the job is on the screen (R1-U8): the walker visits only
    # that part, so an off-screen pixel costs nothing.
    lo, hi = cb.const(18, ON_SCREEN_LO), cb.const(18, ON_SCREEN_HI)
    job_visible = m.wire("job_visible", 1)
    with m.continuous:
        job_visible.in_ = (op2("le", 18, "x0_vis", ex0.out, hi) & op2("ge", 18, "x1_vis", ex1.out, lo) &
                           op2("le", 18, "y0_vis", ey0.out, hi) & op2("ge", 18, "y1_vis", ey1.out, lo)) @ cb.HI
    x_clip_lo = op2("lt", 18, "x_clip_lo", ex0.out, lo)
    x_clip_hi = op2("gt", 18, "x_clip_hi", ex1.out, hi)
    y_clip_lo = op2("lt", 18, "y_clip_lo", ey0.out, lo)
    y_clip_hi = op2("gt", 18, "y_clip_hi", ey1.out, hi)

    # Walker counters: the current pixel (px, py) and where rows start and end.
    # 8 bits each: screen columns and rows are 0..127, and 128 ends a loop.
    px, py = m.reg(8, "px"), m.reg(8, "py")
    x_first, x_last, y_last = m.reg(8, "x_first"), m.reg(8, "x_last"), m.reg(8, "y_last")
    with m.group("walk_start") as walk_start:
        x_first.in_ = x_clip_lo @ cb.const(8, 0)
        x_first.in_ = ~x_clip_lo @ bits("ex0_col", ex0.out, 18, 0, 7)
        x_last.in_ = x_clip_hi @ cb.const(8, 127)
        x_last.in_ = ~x_clip_hi @ bits("ex1_col", ex1.out, 18, 0, 7)
        py.in_ = y_clip_lo @ cb.const(8, 0)
        py.in_ = ~y_clip_lo @ bits("ey0_row", ey0.out, 18, 0, 7)
        y_last.in_ = y_clip_hi @ cb.const(8, 127)
        y_last.in_ = ~y_clip_hi @ bits("ey1_row", ey1.out, 18, 0, 7)
        for r in (x_first, x_last, py, y_last):
            r.write_en = cb.HI
        walk_start.done = py.done
    with m.group("row_start") as row_start:
        px.in_ = x_first.out
        px.write_en = cb.HI
        row_start.done = px.done
    py_next = op2("add", 8, "py_next", py.out, cb.const(8, 1))
    with m.group("row_next") as row_next:
        py.in_ = py_next
        py.write_en = cb.HI
        row_next.done = py.done
    rows_left = m.le(8, "rows_left")
    with m.comb_group("rows_left_cond") as rows_left_cond:
        rows_left.left = py.out
        rows_left.right = y_last.out
    cols_left = m.le(8, "cols_left")
    with m.comb_group("cols_left_cond") as cols_left_cond:
        cols_left.left = px.out
        cols_left.right = x_last.out

    # -- one pixel ----------------------------------------------------------------
    # Is it drawn? RECTFILL: always. RECT: only on the rectangle's edge.
    # (The mode is the command's own opcode, still in hdr.)
    px_pos = cat("px_pos", cb.const(10, ON_SCREEN_LO >> 8), 10, px.out, 8)
    py_pos = cat("py_pos", cb.const(10, ON_SCREEN_LO >> 8), 10, py.out, 8)
    on_edge = (op2("eq", 18, "on_left", px_pos, ex0.out) | op2("eq", 18, "on_right", px_pos, ex1.out) |
               op2("eq", 18, "on_top", py_pos, ey0.out) | op2("eq", 18, "on_bottom", py_pos, ey1.out))
    draw = m.wire("draw", 1)
    with m.continuous:
        draw.in_ = (is_op["RECTFILL"] | (is_op["RECT"] & on_edge)) @ cb.HI

    # Its colour: the current colour, through the draw palette.
    src_col = pen.out
    pal_out = op2("rsh", 64, "pal_lookup", draw_pal.out, nibble_shift("src_shift", src_col))
    pix = bits("pix", pal_out, 64, 0, 3)

    # Its screen byte: 0x6000 + 64 * y + x / 2, i.e. {3'b011, y[6:0], x[6:1]}.
    pix_addr = cat("pix_addr", cat("pix_addr_hi", cb.const(3, SCREEN_BASE >> 13), 3,
                                   bits("py_row", py.out, 8, 0, 6), 7), 10,
                   bits("px_byte", px.out, 8, 1, 6), 6)
    px_odd = bits("px_odd", px.out, 8, 0, 0)        # odd x: the byte's high half
    old = vram.read_data
    with_hi = op2("or_", 8, "with_hi", op2("and_", 8, "keep_lo", old, cb.const(8, 0x0F)),
                  cat("pix_hi", pix, 4, cb.const(4, 0), 4))
    with_lo = op2("or_", 8, "with_lo", op2("and_", 8, "keep_hi", old, cb.const(8, 0xF0)),
                  pad("pix_lo", pix, 4, 8))

    # Two one-cycle steps: read the screen byte, then write it back with this
    # pixel's half replaced. A pixel that is not drawn keeps the write off.
    with m.static_group("pix_read", 1):
        vram.addr0 = pix_addr
        vram.content_en = cb.HI
    px_next = op2("add", 8, "px_next", px.out, cb.const(8, 1))
    with m.static_group("pix_write", 1):
        vram.addr0 = pix_addr
        vram.write_data = px_odd @ with_hi
        vram.write_data = ~px_odd @ with_lo
        vram.write_en = draw.out @ cb.HI
        vram.content_en = draw.out @ cb.HI
        px.in_ = px_next
        px.write_en = cb.HI

    walk = cb.if_(job_visible.out, [
        walk_start,
        cb.while_with(cb.CellAndGroup(rows_left, rows_left_cond), [
            row_start,
            cb.while_with(cb.CellAndGroup(cols_left, cols_left_cond),
                          cb.static_seq(m.get_group("pix_read"), m.get_group("pix_write"))),
            row_next,
        ]),
    ])

    # ---- VRAM_WRITE and VRAM_READ (P3) ------------------------------------------------
    # Both move bytes between VRAM and 32-bit words, low byte first, one byte
    # a step, and share their registers:
    mem_addr = m.reg(16, "mem_addr")   # next VRAM address; wraps at 64 KB
    mem_left = m.reg(32, "mem_left")   # bytes still to move
    data = m.reg(32, "data")           # the word being unpacked or packed
    bk = m.reg(3, "bk")                # bytes of it done, 0..4
    mem_addr_next = op2("add", 16, "mem_addr_next", mem_addr.out, cb.const(16, 1))
    mem_left_next = op2("sub", 32, "mem_left_next", mem_left.out, cb.const(32, 1))
    bk_next = op2("add", 3, "bk_next", bk.out, cb.const(3, 1))

    with m.group("mem_start") as mem_start:    # a0 = address, a1 = length
        mem_addr.in_ = bits("a0_addr", args[0].out, 32, 0, 15)
        mem_addr.write_en = cb.HI
        mem_left.in_ = args[1].out
        mem_left.write_en = cb.HI
        mem_start.done = mem_left.done

    bytes_left = m.neq(32, "bytes_left")
    with m.comb_group("bytes_left_cond") as bytes_left_cond:
        bytes_left.left = mem_left.out
        bytes_left.right = cb.const(32, 0)
    # More bytes, and room in this word: (mem_left != 0) and (bk != 4).
    word_more = m.and_(1, "word_more")
    word_left_ne, bk_ne_4 = m.neq(32, "word_left_ne"), m.neq(3, "bk_ne_4")
    with m.comb_group("word_more_cond") as word_more_cond:
        word_left_ne.left = mem_left.out
        word_left_ne.right = cb.const(32, 0)
        bk_ne_4.left = bk.out
        bk_ne_4.right = cb.const(3, 4)
        word_more.left = word_left_ne.out
        word_more.right = bk_ne_4.out

    # VRAM_WRITE: the length must fit in the data words the command carries,
    # (count - 2) * 4 bytes, or it is an error and nothing is written. This
    # is known before any data word is taken.
    data_bytes = pad("data_bytes", cat("data_words_x4", op2("sub", 8, "data_words", count.out, cb.const(8, 2)), 8,
                                       cb.const(2, 0), 2), 10, 32)
    length_ok = op2("le", 32, "length_ok", args[1].out, data_bytes)

    # Take the next data word from the command FIFO (waiting if it is not
    # there yet), like read_arg.
    with m.group("vw_take") as vw_take:
        data.in_ = this.cmd_data
        data.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        left.in_ = left_next.out
        left.write_en = this.cmd_valid
        bk.in_ = cb.const(3, 0)
        bk.write_en = this.cmd_valid
        vw_take.done = data.done
    # Write its low byte, then shift the next byte down: one cycle a byte.
    with m.static_group("vw_byte", 1):
        vram.addr0 = mem_addr.out
        vram.write_data = bits("data_low", data.out, 32, 0, 7)
        vram.write_en = cb.HI
        vram.content_en = cb.HI
        data.in_ = op2("rsh", 32, "data_shifted", data.out, cb.const(32, 8))
        data.write_en = cb.HI
        mem_addr.in_ = mem_addr_next
        mem_addr.write_en = cb.HI
        mem_left.in_ = mem_left_next
        mem_left.write_en = cb.HI
        bk.in_ = bk_next
        bk.write_en = cb.HI

    vram_write = [mem_start, cb.if_(length_ok, [
        cb.while_with(cb.CellAndGroup(bytes_left, bytes_left_cond), [
            vw_take,
            cb.while_with(cb.CellAndGroup(word_more, word_more_cond), m.get_group("vw_byte")),
        ]),
    ], count_error)]

    # VRAM_READ: fill a word a byte at a time, then push it.
    with m.group("vr_word_start") as vr_word_start:
        data.in_ = cb.const(32, 0)
        data.write_en = cb.HI
        bk.in_ = cb.const(3, 0)
        bk.write_en = cb.HI
        vr_word_start.done = data.done
    with m.static_group("vr_ask", 1):     # read the byte...
        vram.addr0 = mem_addr.out
        vram.content_en = cb.HI
    byte_at = op2("lsh", 32, "byte_at", pad("read_wide", vram.read_data, 8, 32),
                  pad("bk_x8", cat("bk_bits", bk.out, 3, cb.const(3, 0), 3), 6, 32))
    with m.static_group("vr_take", 1):    # ...and put it in place: data |= byte << 8 * bk
        data.in_ = op2("or_", 32, "data_with_byte", data.out, byte_at)
        data.write_en = cb.HI
        mem_addr.in_ = mem_addr_next
        mem_addr.write_en = cb.HI
        mem_left.in_ = mem_left_next
        mem_left.write_en = cb.HI
        bk.in_ = bk_next
        bk.write_en = cb.HI
    # Push the word, waiting while the read-back FIFO is full. The 1-bit
    # register only exists to give the group a done signal.
    pushed = m.reg(1, "pushed")
    with m.group("vr_push") as vr_push:
        this.rb_word = data.out
        this.rb_push = ~this.rb_full @ cb.HI
        pushed.in_ = cb.HI
        pushed.write_en = ~this.rb_full @ cb.HI
        vr_push.done = pushed.done

    # At most VRAM_READ_MAX (4 096) bytes, what the read-back FIFO holds; a
    # longer read is an error and sends nothing (M2-Q1).
    read_ok = op2("le", 32, "read_ok", args[1].out, cb.const(32, CONST["VRAM_READ_MAX"]))
    vram_read = cb.if_(read_ok, [
        mem_start,
        cb.while_with(cb.CellAndGroup(bytes_left, bytes_left_cond), [
            vr_word_start,
            cb.while_with(cb.CellAndGroup(word_more, word_more_cond),
                          cb.static_seq(m.get_group("vr_ask"), m.get_group("vr_take"))),
            vr_push,
        ]),
    ], count_error)

    # ---- the command loop -------------------------------------------------------------
    # Choose the command: an if / else-if chain on the is_op wires. Opcodes
    # without hardware yet do nothing (their words are still read).
    handlers = {
        "RESET": reset_state,
        "CLS": cls,
        "FLIP": flip,
        "CAMERA": set_camera,
        "SET_COLOR": set_color,
        "PAL": set_pal,
        "PAL_RESET": pal_reset,
        "PALT": set_palt,
        "RECT RECTFILL": [rect_job, walk],
        "VRAM_WRITE": vram_write,
        "VRAM_READ": vram_read,   # one branch for both: the walker's mode is the opcode
    }
    run = cb.ast.Empty()
    for names, body in reversed(list(handlers.items())):
        names = names.split()
        if len(names) == 1:
            test = is_op[names[0]]
        else:
            either = m.wire("is_" + "_or_".join(n.lower() for n in names), 1)
            guard = is_op[names[0]]
            for n in names[1:]:
                guard = guard | is_op[n]
            with m.continuous:
                either.in_ = guard @ cb.HI
            test = either.out
        run = cb.if_(test, body, run)
    one_command = [
        read_header,
        start_args,
        cb.if_(ok.out,
               [cb.while_with(cb.CellAndGroup(more_args, more_args_cond), read_arg), run],
               count_error),
        cb.while_with(cb.CellAndGroup(words_left, words_left_cond), drop_word),
    ]
    always = m.eq(1, "always_true")  # "forever" is a SystemVerilog keyword
    with m.comb_group("forever_cond") as forever_cond:
        always.left = cb.const(1, 0)
        always.right = cb.const(1, 0)
    m.control += [reset_state, power_on,
                  cb.while_with(cb.CellAndGroup(always, forever_cond), one_command)]
    return prog.program


if __name__ == "__main__":
    build().emit()
