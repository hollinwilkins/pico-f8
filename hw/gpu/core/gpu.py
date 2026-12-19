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

    # ---- the command loop -------------------------------------------------------------
    # Choose the command: an if / else-if chain on the is_op wires. Opcodes
    # without hardware yet do nothing (their words are still read).
    handlers = {
        "RESET": reset_state,
        "CLS": cls,
        "FLIP": flip,
    }
    run = cb.ast.Empty()
    for name, body in reversed(list(handlers.items())):
        run = cb.if_(is_op[name], body, run)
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
