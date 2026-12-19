"""M2-I2: cost of choosing between commands.

Pops N header words from the FIFO and, by the opcode in bits 31:24, runs
one of 16 one-cycle groups (each adds its opcode's weight to a total).
  dispatch.py chain   an if / else-if chain, tested in opcode order
  dispatch.py chainwire  the same chain, tests computed by continuous wires
  dispatch.py tree    a binary tree of ifs on the opcode's bits
"""
import sys
import calyx.builder as cb

MODE = sys.argv[1]
DYN = len(sys.argv) > 2 and sys.argv[2] == "dyn"  # handlers with variable timing
N = 1000
OPS = 16


def build():
    prog = cb.Builder()
    m = prog.component("main")
    m.input("cmd_valid", 1)
    m.input("cmd_data", 32)
    m.output("cmd_pop", 1)
    m.output("total", 32)
    this = m.this()

    op = m.reg(4, "op")
    opslice = m.bit_slice("opslice", 32, 24, 27, 4)
    acc = m.reg(32, "acc")
    add = m.add(32, "add")
    i = m.reg(32, "i")
    inc = m.add(32, "inc")
    lt = m.lt(32, "lt")

    with m.group("pop") as pop:
        opslice.in_ = this.cmd_data
        op.in_ = opslice.out
        op.write_en = this.cmd_valid
        this.cmd_pop = this.cmd_valid
        inc.left = i.out
        inc.right = cb.const(32, 1)
        i.in_ = inc.out
        i.write_en = this.cmd_valid
        pop.done = op.done

    arms = []
    for k in range(OPS):
        if DYN:
            # A dynamic group, like a command's drawing loop: done comes from
            # the register, so Calyx cannot know its length in advance.
            with m.group(f"op{k}") as g:
                add.left = acc.out
                add.right = cb.const(32, k * k + 1)
                acc.in_ = add.out
                acc.write_en = cb.HI
                g.done = acc.done
            arms.append(g)
            continue
        with m.static_group(f"op{k}", 1):
            add.left = acc.out
            add.right = cb.const(32, k * k + 1)
            acc.in_ = add.out
            acc.write_en = cb.HI
        arms.append(m.get_group(f"op{k}"))

    with m.comb_group("cond") as cond:
        lt.left = i.out
        lt.right = cb.const(32, N)
    with m.continuous:
        this.total = acc.out

    if MODE == "chainwire":
        body = arms[OPS - 1]
        tests = []
        for k in range(OPS - 1):
            e = m.eq(4, f"is{k}")
            with m.continuous:
                e.left = op.out
                e.right = cb.const(4, k)
            tests.append(e)
        for k in range(OPS - 2, -1, -1):
            body = cb.if_(tests[k].out, arms[k], body)
    elif MODE == "chain":
        eqs = []
        for k in range(OPS - 1):
            e = m.eq(4, f"is{k}")
            with m.comb_group(f"test{k}") as g:
                e.left = op.out
                e.right = cb.const(4, k)
            eqs.append((e, g))
        body = arms[OPS - 1]
        for k in range(OPS - 2, -1, -1):
            body = cb.if_with(cb.CellAndGroup(*eqs[k]), arms[k], body)
    else:
        bits = []
        for b in range(4):
            s = m.bit_slice(f"bit{b}", 4, b, b, 1)
            with m.continuous:
                s.in_ = op.out
            bits.append(s)

        def tree(b, lo):
            if b < 0:
                return arms[lo]
            return cb.if_(bits[b].out, tree(b - 1, lo + (1 << b)), tree(b - 1, lo))
        body = tree(3, 0)

    m.control += cb.while_with(cb.CellAndGroup(lt, cond), [pop, body])
    return prog.program


if __name__ == "__main__":
    build().emit()
