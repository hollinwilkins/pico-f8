"""M2-I3: a design about the size of the GPU, to time Calyx, Verilator and
the simulation. Sixteen copies of exp3's sprite loop (one per opcode), a
FIFO reader and a dispatcher; all share one VRAM.

Header word: [27:24] handler, [23:16] size, [15:8] x0, [7:0] y0. The
handler copies a size x size square from sprite (handler * 8, 0).
"""
import pathlib
import sys
import calyx.builder as cb

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "exp3"))
from pixels import draw_component  # noqa: E402

COPIES = int(sys.argv[1]) if len(sys.argv) > 1 else 16
N = int(sys.argv[2]) if len(sys.argv) > 2 else 2000


def build():
    prog = cb.Builder()
    draws = [draw_component(prog, f"draw{k}", "spr4", ref=True) for k in range(COPIES)]
    m = prog.component("main")
    m.input("cmd_valid", 1)
    m.input("cmd_data", 32)
    m.output("cmd_pop", 1)
    this = m.this()
    vram = m.seq_mem_d1("vram", 8, 65536, 16, is_external=True)

    hdr = m.reg(32, "hdr")
    i = m.reg(32, "i")
    inc = m.add(32, "inc")
    lt = m.lt(32, "lt")
    op = m.bit_slice("op", 32, 24, 27, 4)
    size = m.bit_slice("size", 32, 16, 23, 8)
    x0 = m.bit_slice("x0", 32, 8, 15, 8)
    y0 = m.bit_slice("y0", 32, 0, 7, 8)
    x1 = m.add(8, "x1")
    y1 = m.add(8, "y1")
    with m.continuous:
        op.in_ = hdr.out
        size.in_ = hdr.out
        x0.in_ = hdr.out
        y0.in_ = hdr.out
        x1.left = x0.out
        x1.right = size.out
        y1.left = y0.out
        y1.right = size.out

    with m.group("pop") as pop:
        hdr.in_ = this.cmd_data
        hdr.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        inc.left = i.out
        inc.right = cb.const(32, 1)
        i.in_ = inc.out
        i.write_en = this.cmd_valid
        pop.done = hdr.done
    with m.comb_group("cond") as cond:
        lt.left = i.out
        lt.right = cb.const(32, N)

    cells = [m.cell(f"d{k}", d) for k, d in enumerate(draws)]
    tests = []
    for k in range(COPIES - 1):
        e = m.eq(4, f"is{k}")
        with m.continuous:
            e.left = op.out
            e.right = cb.const(4, k)
        tests.append(e)

    def call(k):
        return cb.invoke(cells[k], in_x0=x0.out, in_y0=y0.out, in_x1=x1.out, in_y1=y1.out,
                         in_sx=cb.const(8, k * 8), in_sy=cb.const(8, 0), in_col=cb.const(4, 0),
                         ref_vram=vram)
    body = call(COPIES - 1)
    for k in range(COPIES - 2, -1, -1):
        body = cb.if_(tests[k].out, call(k), body)

    m.control += cb.while_with(cb.CellAndGroup(lt, cond), [pop, body])
    return prog.program


if __name__ == "__main__":
    build().emit()
