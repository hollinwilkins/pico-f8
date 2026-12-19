"""R6 experiment 1 (M2-I1): pop N words from an outside FIFO and add them up.

The FIFO is outside Calyx. main sees it through three ports: cmd_valid
(the FIFO is not empty), cmd_data (the oldest word) and cmd_pop (take it).

  pop.py <N> 1   two groups per word: pop into a register, then add
  pop.py <N> 2   one group per word: pop, add and count together
"""
import sys
import calyx.builder as cb

N = int(sys.argv[1]) if len(sys.argv) > 1 else 1000
VARIANT = int(sys.argv[2]) if len(sys.argv) > 2 else 1


def build():
    prog = cb.Builder()
    m = prog.component("main")
    m.input("cmd_valid", 1)
    m.input("cmd_data", 32)
    m.output("cmd_pop", 1)
    m.output("sum", 32)
    this = m.this()

    acc = m.reg(32, "acc")
    i = m.reg(32, "i")
    add = m.add(32, "add")
    inc = m.add(32, "inc")
    lt = m.lt(32, "lt")

    def count():
        inc.left = i.out
        inc.right = cb.const(32, 1)
        i.in_ = inc.out

    if VARIANT == 1:
        word = m.reg(32, "word")
        # Wait until the FIFO has a word, then latch it and pop it in the
        # same cycle. word.done is high the cycle after; Calyx turns the
        # group off in that cycle, so pop fires exactly once.
        with m.group("pop") as pop:
            word.in_ = this.cmd_data
            word.write_en = this.cmd_valid
            this.cmd_pop = this.cmd_valid
            pop.done = word.done
        with m.group("accumulate") as accumulate:
            add.left = acc.out
            add.right = word.out
            acc.in_ = add.out
            acc.write_en = cb.HI
            count()
            i.write_en = cb.HI
            accumulate.done = acc.done
        body = [pop, accumulate]
    else:
        # The same wait, but the word is added straight from the FIFO.
        with m.group("pop_add") as pop_add:
            add.left = acc.out
            add.right = this.cmd_data
            acc.in_ = add.out
            acc.write_en = this.cmd_valid
            count()
            i.write_en = this.cmd_valid
            this.cmd_pop = this.cmd_valid
            pop_add.done = acc.done
        body = pop_add

    with m.comb_group("cond") as cond:
        lt.left = i.out
        lt.right = cb.const(32, N)

    with m.continuous:
        this.sum = acc.out

    m.control += cb.while_with(cb.CellAndGroup(lt, cond), body)
    return prog.program


if __name__ == "__main__":
    build().emit()
