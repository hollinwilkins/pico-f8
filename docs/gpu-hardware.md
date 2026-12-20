# The pico-f8 GPU hardware: a guide for newcomers

Status: covers all of milestone 2: the command reader, `RESET`, `CLS` and
`FLIP` (P1); the draw state and rectangles (P2); reading and writing VRAM
(P3); sprites, text and the map (P4); random and malformed commands (P5);
the game, frame by frame (P6); and the build for the FPGA (P7). The design and
its reasons are in [milestone2.md](planning/milestone2.md); this guide
explains how the hardware works, for a reader who has written software but
never hardware.

Contents

- [1. How to read this guide](#1-how-to-read-this-guide)
- [2. Hardware in five minutes](#2-hardware-in-five-minutes)
  - [2.1 What an FPGA is](#21-what-an-fpga-is)
  - [2.2 Wires and registers](#22-wires-and-registers)
  - [2.3 The clock](#23-the-clock)
  - [2.4 Simulation and the real chip](#24-simulation-and-the-real-chip)
- [3. The GPU from the outside](#3-the-gpu-from-the-outside)
- [4. Our SystemVerilog building blocks](#4-our-systemverilog-building-blocks)
  - [4.1 Reading SystemVerilog](#41-reading-systemverilog)
  - [4.2 The command FIFO](#42-the-command-fifo)
  - [4.3 The RAM](#43-the-ram)
  - [4.4 The top module](#44-the-top-module)
- [5. Calyx in brief](#5-calyx-in-brief)
  - [5.1 Why Calyx](#51-why-calyx)
  - [5.2 Cells, groups and done](#52-cells-groups-and-done)
  - [5.3 Control: seq, while, if](#53-control-seq-while-if)
  - [5.4 Static groups](#54-static-groups)
  - [5.5 calyx-py and the build steps](#55-calyx-py-and-the-build-steps)
- [6. The core, part by part](#6-the-core-part-by-part)
  - [6.1 Ports and memories](#61-ports-and-memories)
  - [6.2 Reading a command](#62-reading-a-command)
  - [6.3 Checking a command](#63-checking-a-command)
  - [6.4 Choosing a command](#64-choosing-a-command)
  - [6.5 RESET](#65-reset)
  - [6.6 CLS](#66-cls)
  - [6.7 FLIP](#67-flip)
  - [6.8 Always-on logic, written as expressions](#68-always-on-logic-written-as-expressions)
  - [6.9 The draw-state commands](#69-the-draw-state-commands)
  - [6.10 The walker: drawing rectangles](#610-the-walker-drawing-rectangles)
  - [6.11 Sprites and text: the walker's other modes](#611-sprites-and-text-the-walkers-other-modes)
  - [6.12 MAP: one sprite per cell](#612-map-one-sprite-per-cell)
  - [6.13 VRAM_WRITE: bytes from the command FIFO](#613-vram_write-bytes-from-the-command-fifo)
  - [6.14 VRAM_READ: bytes into the read-back FIFO](#614-vram_read-bytes-into-the-read-back-fifo)
  - [6.15 Where the cycles go](#615-where-the-cycles-go)
- [7. Testing](#7-testing)
  - [7.1 Traces](#71-traces)
  - [7.2 The lockstep test bench](#72-the-lockstep-test-bench)
  - [7.3 Running the tests](#73-running-the-tests)
  - [7.4 When a test fails](#74-when-a-test-fails)
- [8. On the FPGA](#8-on-the-fpga)
  - [8.1 What Vivado does](#81-what-vivado-does)
  - [8.2 How big it is](#82-how-big-it-is)
  - [8.3 How fast it can run](#83-how-fast-it-can-run)
- [Appendix A. Glossary](#appendix-a-glossary)
- [Appendix B. Files](#appendix-b-files)

## 1. How to read this guide

Read sections 2 to 5 once, in order: they are the background. Section 6
then follows one command from the moment its words arrive to the moment
its pixels are in memory, with the source open beside you:

- [`hw/gpu/rtl/`](../hw/gpu/rtl/): the SystemVerilog parts (section 4).
- [`hw/gpu/core/gpu.py`](../hw/gpu/core/gpu.py): the Calyx core (section 6).
- [`hw/gpu/tb/gpu_tb.cpp`](../hw/gpu/tb/gpu_tb.cpp): the test bench
  (section 7).

Words in *italics* the first time they appear are in the
[glossary](#appendix-a-glossary).

## 2. Hardware in five minutes

### 2.1 What an FPGA is

A CPU runs a program: one instruction after another, each using the same
adder, the same registers. An *FPGA* (field-programmable gate array) has no
program. It is a chip full of small, unconnected parts, and a *bitstream*
file says how to wire them together. Once loaded, the wiring *is* the
design: if it has 40 adders, there are 40 adders, all working at the same
time.

The parts that matter to us, all on the KV260's chip:

| Part | What it does | KV260 has about |
|---|---|---|
| LUT (look-up table) | Any small logic function: up to 6 bits in, 1 bit out | 117 000 |
| Flip-flop | Stores one bit until the next clock edge | 234 000 |
| Block RAM | A 4.5 KB memory with one or two ports | 144 (≈ 650 KB) |
| UltraRAM | A larger 36 KB memory | 64 (≈ 2.3 MB) |

Our GPU uses 18 block RAMs (16 for the 64 KB of VRAM, 2 for the 8 KB
display buffer), about 3 100 LUTs and 900 flip-flops (*measured* in P7,
[section 8](#8-on-the-fpga)). The rest is left for the CPU and video output in later milestones.

### 2.2 Wires and registers

Hardware has two kinds of thing, and every design is made from them:

- **Logic on wires** (*combinational logic*). An adder's output is always
  the sum of its inputs. Change an input and the output follows a moment
  later, with no step in between. There is no "run the adder": it is
  always adding.
- **Registers.** A register holds a value. It only takes a new value at a
  clock edge, and only when its write-enable input is high. Between edges
  its output does not change, whatever its input does.

Registers are what make hardware step from one state to the next. The
pattern is always the same: registers feed logic, logic computes the next
values, and at the next clock edge the registers take them.

### 2.3 The clock

The *clock* is a signal that goes up and down forever, 100 million times a
second in our GPU (100 MHz). Every register in the design updates on the
*rising edge*, when the clock goes from low to high. The time from one
rising edge to the next is one *cycle* (10 ns at 100 MHz). Hardware speed
is counted in cycles: "FLIP takes 24 593 cycles" means 0.25 ms.

![Timing diagram: a register's output q changes only at a rising clock edge, and only when write_en is high; at the first edge write_en is low and q keeps 0, at the second it takes 9, later it takes 2](img/gpu-hw-register.svg)

Read diagrams like this one left to right as time. Each row is one signal;
high is 1, low is 0. A row drawn as a band with a value written in it is a
number several bits wide (a *bus*). In the diagram the register's input `d`
changes in the middle of cycles, but its output `q` only changes at a red
edge, and only where `write_en` was high just before the edge.

Logic between registers must settle within one cycle. The longest chain of
logic in a design sets how fast its clock can go. Ours could run at about
141 MHz, so 100 MHz is safe ([8.3](#83-how-fast-it-can-run)).

### 2.4 Simulation and the real chip

The same SystemVerilog can be run two ways:

- **Simulated** on the PC with *Verilator*, which turns the design into a
  C++ class. Calling its `eval()` with the clock high is one rising edge. A
  C++ *test bench* drives the inputs and checks the outputs. This is how
  all of milestone 2 is tested: fast to rebuild, and every signal and
  memory can be inspected.
- **Built for the FPGA** with *Vivado*, AMD's tool. It maps the design onto
  LUTs, flip-flops and RAMs, places them on the chip, and reports whether
  the wiring is fast enough for the clock asked for. P7 does this for the
  GPU on its own; the KV260 runs it in milestone 4.

## 3. The GPU from the outside

![The GPU: the command FIFO feeds the Calyx core, which reads and writes VRAM and copies the screen to the display buffer](planning/img/m2-gpu-blocks.svg)

The GPU is one module, `pf8_gpu`. To the CPU (and the test bench, which
stands in for the CPU in milestone 2) it is a handful of signals:

| Signal | Direction | Meaning |
|---|---|---|
| `clk`, `reset` | in | The clock; `reset` held high puts everything in its starting state |
| `cmd_push`, `cmd_data` | in | Push one 32-bit command word into the FIFO this cycle |
| `cmd_full` | out | The FIFO is full; don't push |
| `rb_data`, `rb_empty` | out | The oldest word `VRAM_READ` has sent back, and whether there is one |
| `rb_pop` | in | Take that word |
| `idle` | out | Every word pushed so far has been run |
| `flips` | out | How many frames have finished (`FLIP` commands run) |
| `errors` | out | How many malformed commands were skipped |
| `disp_pal` | out | The palette of the frame in the display buffer, for video output (M4) |

The commands are the ones the SDK sends and the reference model runs
([gpu-api.md](gpu-api.md#command-encoding-first-version-subset)): a header
word with the opcode, argument count and flags, then the argument words.

Inside are five parts:

- **The command FIFO** ([4.2](#42-the-command-fifo)): a queue of up to 512
  words, so the CPU can push a burst and get on with its work.
- **VRAM** ([4.3](#43-the-ram)): 64 KB, one byte per address, laid out like
  PICO-8's memory. The screen is the 8 KB at `0x6000`, two pixels a byte.
- **The display buffer**: 8 KB, the last finished frame. `FLIP` copies the
  screen here; the video output (M4) will read it.
- **The read-back FIFO**: a second queue, of up to 1 024 words, the other
  way: `VRAM_READ` puts the bytes it reads here for the CPU to take
  ([6.14](#614-vram_read-bytes-into-the-read-back-fifo)).
- **The Calyx core** ([section 6](#6-the-core-part-by-part)): reads
  commands from the FIFO and runs them.

The first four are small SystemVerilog modules we wrote ourselves; the core
is written in Calyx.

## 4. Our SystemVerilog building blocks

### 4.1 Reading SystemVerilog

Enough to read our three files:

```systemverilog
module pf8_ram #(parameter int WIDTH = 8) (   // a module with a parameter
    input  logic             clk,             // 1-bit input
    input  logic [WIDTH-1:0] write_data,      // WIDTH-bit input, bits numbered WIDTH-1 down to 0
    output logic             done
);
    logic [7:0] mem[256];          // an array: 256 entries of 8 bits
    assign x = a + b;              // a wire: x always equals a + b
    always_ff @(posedge clk) begin // registers: this runs at each rising edge
        if (reset) done <= 1'b0;   // "<=": takes the new value at the edge
        else done <= go;
    end
endmodule
```

- `logic [7:0]` is an 8-bit value. `1'b0` is a 1-bit zero; `'0` is all
  zeros at whatever width is needed.
- `assign` describes logic on wires ([2.2](#22-wires-and-registers)).
- Everything assigned inside `always_ff @(posedge clk)` is a register. All
  of its `<=` assignments happen together at the edge, so the order of the
  lines does not matter: every right-hand side sees the values from before
  the edge.
- A module is used by *instantiating* it, giving it an instance name and
  connecting its ports: `pf8_fifo #(.WIDTH(32)) cmd_fifo (.clk, .push(cmd_push), ...)`.
  `.clk` alone is short for `.clk(clk)`.

### 4.2 The command FIFO

[`pf8_fifo.sv`](../hw/gpu/rtl/pf8_fifo.sv) is a *FIFO* (first in, first
out): a queue. Words go in with `push` and come out in the same order with
`pop`. It is a ring buffer, the same idea as in software:

![The FIFO as a ring of slots: rd points at the oldest word, which is on pop_data; wr points at the slot the next push writes; after the last slot comes slot 0](img/gpu-hw-fifo.svg)

- `mem` is the ring: 512 slots of 32 bits.
- `wr` is where the next pushed word goes; `rd` is the oldest word.
- A push writes `mem[wr]` and moves `wr` on; a pop moves `rd` on. Both
  happen at the clock edge, and both can happen in the same cycle.
- Each pointer has one more bit than the slot number needs (10 bits for 512
  slots). The extra bit flips each time the pointer goes round the ring.
  When `wr` equals `rd` the FIFO is empty; when they point at the same slot
  but the extra bits differ, `wr` is a whole lap ahead and the FIFO is full.

Our FIFO is *first-word fall-through*: `pop_data` is always
`mem[rd]`, so the oldest word is already there to look at before it is
popped. The core looks at the word, uses it, and pops it in the same cycle.

`empty`, `full` and `pop_data` are `assign`s: logic on wires, ready in the
same cycle the pointers change. Vivado will build `mem` from block RAM or
LUT RAM, whichever fits; P7 shows which.

### 4.3 The RAM

[`pf8_ram.sv`](../hw/gpu/rtl/pf8_ram.sv) is a memory with one *port*: one
read or one write per cycle, at the address on `addr0`.

- Set `content_en` high to use the memory this cycle. With `write_en` high
  too it writes `write_data`; otherwise it reads.
- A read's answer appears on `read_data` one cycle later, and stays there
  until the next access. Block RAM on an FPGA works this way: it has a
  register on its output.
- `done` goes high one cycle after `content_en`, so the core knows the read
  or write has finished.

These are the same ports and the same timing as Calyx's own memory,
`seq_mem_d1`, so the core can be written as if it had a Calyx memory, and
the real memory lives outside it ([5.5](#55-calyx-py-and-the-build-steps)).

The `/*verilator public_flat_rw*/` comment on `mem` lets the test bench read
the whole memory directly, so it can compare every byte with the reference
model ([7.2](#72-the-lockstep-test-bench)). Vivado ignores it.

### 4.4 The top module

[`pf8_gpu.sv`](../hw/gpu/rtl/pf8_gpu.sv) has no logic of its own. It
instantiates two FIFOs (commands in, 512 words; read-back out, 1 024
words), two RAMs (VRAM with 16 address bits, the display buffer with 13)
and the core, `main`, and connects them. Two lines are worth
a look:

- `.go(!reset)`: a Calyx component starts when its `go` input goes high.
  Ours starts as soon as reset ends and never finishes
  ([6.4](#64-choosing-a-command)).
- `assign idle = core_idle && cmd_empty`: the core says it is idle while it
  waits for a header word; the GPU is only idle if, on top of that, there
  are no words left in the FIFO.

## 5. Calyx in brief

### 5.1 Why Calyx

Hardware that does one thing after another (read a word, then check it,
then loop over 8 192 bytes) needs a *state machine*: a register holding
"which step am I on", and logic choosing the next step. Writing those by
hand in SystemVerilog is where most beginner bugs live: an off-by-one
cycle, a signal left on a cycle too long.

*Calyx* splits a design into two halves:

- **What happens**: small *groups* of wire assignments, each one step.
- **When**: a *control* program written like ordinary code (`seq`, `while`,
  `if`) that says which group runs when.

The Calyx compiler writes the state machine. We write the steps and their
order, and it generates SystemVerilog.

### 5.2 Cells, groups and done

- A *cell* is a piece of hardware: a register (`std_reg`), an adder
  (`std_add`), a comparator (`std_eq`, `std_lt`), a memory.
- A *group* is a set of assignments that connect cells for one step. They
  only take effect while the group is running. Every group says when it has
  finished with its `done` signal.

The commonest group writes a register:

```python
with m.group("start_screen_loop") as start_screen_loop:
    i.in_ = cb.const(14, 0)      # the register's input: 0
    i.write_en = cb.HI           # write it
    start_screen_loop.done = i.done
```

A Calyx register raises its `done` output in the cycle after it is written.
So this group runs for one cycle, the register takes 0 at the edge, `done`
is high in the next cycle, and the control moves on.

Assignments outside any group (`with m.continuous:`) are always on: plain
wires, like SystemVerilog's `assign`.

### 5.3 Control: seq, while, if

The control program is a tree:

- A list `[a, b, c]` runs groups one after another (`seq`).
- `cb.while_with(cond, body)` repeats `body` while a comparator's output is
  1.
- `cb.if_(port, then, else)` runs one branch or the other.

A condition can come from a *comb group*: a group with no `done` that sets
up a comparator's inputs only while the condition is being tested. Or it
can be a wire that is always computed, which is faster
([6.4](#64-choosing-a-command)).

### 5.4 Static groups

A normal group runs until its `done`, so Calyx has to keep checking.
A *static group* says up front how many cycles it takes
(`m.static_group("cls_write", 1)`: exactly one), and `cb.static_seq` runs
static groups back to back with no checks in between. The GPU's inner
loops use them, because every cycle saved there is saved 8 192 times
([6.15](#615-where-the-cycles-go)).

### 5.5 calyx-py and the build steps

We don't write Calyx's text format directly. [`gpu.py`](../hw/gpu/core/gpu.py)
is a Python program that uses *calyx-py*, Calyx's Python library, to build
the design and print it. Being Python, it can do things the text format
can't: make one comparator per opcode in a loop, and read the opcode
numbers from the SDK's header (`pf8cmd.py` parses
[`pf8g_cmd.h`](../sdk/include/pf8g_cmd.h)), so the hardware and the
software can never disagree about them.

The build ([`cmake/Calyx.cmake`](../cmake/Calyx.cmake)) runs three steps:

1. `python3 gpu.py > gpu_core.futil`: the Calyx program.
2. `calyx gpu_core.futil -b verilog --synthesis -p external -o gpu_core.sv`:
   SystemVerilog. `-p external` makes the memories marked
   `is_external=True` into ports on the component, which `pf8_gpu.sv`
   connects to our RAMs ([4.3](#43-the-ram)).
3. Verilator compiles the SystemVerilog and the test bench into one
   program ([7.2](#72-the-lockstep-test-bench)).

Step 2 prints warnings like this:

```
If statement has no comb group and its condition port is_cls.out is unstable
```

They are expected. Calyx warns because the wire an `if` tests could, in
general, change while the `if` is running. Ours can't: they are computed
from the header register `hdr`, which no group writes while a command runs.

## 6. The core, part by part

The core is one Calyx component, `main`. Its whole control program, from the
end of [`gpu.py`](../hw/gpu/core/gpu.py):

```python
one_command = [
    read_header,                                  # 6.2
    start_args,
    cb.if_(ok.out,                                # 6.3
           [while more_args: read_arg, run],      # run = 6.4
           count_error),
    while words_left: drop_word,                  # 6.2
]
m.control += [reset_state, power_on,
              while always_true: one_command]
```

At power-on it sets its draw state ([6.5](#65-reset)) and the display
palette, then runs `one_command` forever.

### 6.1 Ports and memories

- The FIFO connects through three ports: `cmd_valid` (the FIFO is not
  empty), `cmd_data` (the oldest word) and `cmd_pop`.
- `vram` and `disp` are declared as Calyx memories, marked external, so
  they become ports wired to our RAMs.
- `idle`, `flips`, `errors` and `disp_pal` are outputs, driven from
  registers of the same names.

### 6.2 Reading a command

`read_header` takes one word from the FIFO into the 32-bit register `hdr`:

```python
with m.group("read_header") as read_header:
    hdr.in_ = this.cmd_data
    hdr.write_en = this.cmd_valid      # store it only if there is a word
    this.cmd_pop = this.cmd_valid      # and pop it in the same cycle
    this.idle = ~this.cmd_valid @ cb.HI
    read_header.done = hdr.done
```

While the FIFO is empty, `cmd_valid` is 0: nothing is written, `hdr.done`
never comes, and the group simply waits, telling the outside world it is
idle. The cycle a word arrives, the register stores it and the FIFO pops it,
both at the same edge:

![Timing of read_header: it waits while cmd_valid is low; the cycle cmd_valid goes high, cmd_pop and hdr.write_en are high; at the next edge hdr holds the header and the FIFO shows the next word; then hdr.done is high and the next group starts](img/gpu-hw-read-header.svg)

In the `done` cycle (3 in the diagram) the FIFO already shows the next
word, and `cmd_valid` is still high. The group does not pop it again,
because Calyx switches a group's assignments off in the cycle its `done` is
high.

Three wires slice the header into its fields, always on:
`opcode` (bits 31–24), `count` (23–16) and `colour` (3–0).

The argument words are read the same way. `start_args` sets two 8-bit
registers: `idx`, the argument register to fill next (0), and `left`, the
words still in the FIFO (`count`). Then `read_arg` runs once per argument:
it stores the word in `a0`, `a1` or `a2` (whichever `idx` picks), and moves
`idx` up and `left` down. After the command, `drop_word` pops whatever
`left` says is still there.

That last loop keeps the core in step with the stream of words. If a
command is malformed, or has more words than the core used, the leftover
words are thrown away, and the next word read is the next command's
header.

### 6.3 Checking a command

A command is run only if its opcode is known and its argument count is the
one that opcode needs. That check is a single wire, `ok`:

```python
guard = is_op["VRAM_WRITE"] & count_ge_2.out
for name, n in ARGS.items():           # e.g. ("CAMERA", 1), ("RECT", 2), ...
    guard = guard | (is_op[name] & count_is[n])
ok.in_ = guard @ cb.HI
```

`is_op["CAMERA"]` is a comparator, always comparing `opcode` with
`0x03`; `count_is[1]` compares `count` with 1. The Python loop builds one
big OR of ANDs. In hardware this is a few LUTs, and its answer is ready the
cycle after `hdr` is written.

If `ok` is 0, `count_error` adds one to `errors` instead of running
anything, and `drop_word` throws away all the argument words. The reference
model counts the same errors, and the test bench checks the two counts
match.

### 6.4 Choosing a command

```python
run = cb.ast.Empty()
for name, body in reversed(list(handlers.items())):
    run = cb.if_(is_op[name], body, run)
```

This builds `if is_reset: ... else if is_cls: ... else if is_flip: ...`.
Each test is one of the always-on comparators, so choosing costs about 2
cycles. R6 measured the alternative, comb groups that set up a comparator
only when asked, at 21 cycles
([R6 section 6](research/r6-gpu-building-blocks.md#6-choosing-between-commands-m2-i2)).
Opcodes with no hardware yet fall through to `Empty`: their words are read,
and nothing happens.

The outer `while always_true` loop never ends. `always_true` is a
comparator testing `0 == 0` (it can't be called `forever`, which is a
SystemVerilog keyword, and Calyx names cells after their names in the
design).

### 6.5 RESET

`reset_state` writes the draw-state registers' starting values in one
cycle: camera (0, 0), pen colour 6, identity palettes, and only colour 0
transparent. It runs at power-on and for every `RESET` command.

A palette is 16 entries of 4 bits, kept in one 64-bit register: entry `i`
is bits `4i` to `4i + 3`. The identity palette ("colour i stays colour i")
is therefore `0xFEDCBA9876543210`.

### 6.6 CLS

`CLS` fills the 8 192 screen bytes with the colour in the header's flags:

1. `make_fill` builds the byte: the colour in both halves (`c | c << 4`),
   because each byte holds two pixels.
2. `start_screen_loop` sets the 14-bit loop counter `i` to 0.
3. While `i < 8192`, the static group `cls_write` writes the fill byte to
   VRAM address `0x6000 + i` and adds one to `i`, in a single cycle.

The address is always-on logic: `screen_addr = i + 0x6000`. The RAM sees
`content_en` and `write_en` high, and writes at the edge.

### 6.7 FLIP

`FLIP` copies the screen into the display buffer, then the screen palette
into `disp_pal`, and adds one to `flips`:

```python
cb.while_with(in_screen, cb.static_seq(flip_read, flip_write))
```

- `flip_read` (1 cycle) asks VRAM for byte `0x6000 + i`.
- `flip_write` (1 cycle) writes VRAM's `read_data`, which now holds that
  byte ([4.3](#43-the-ram)), to the display buffer at address `i`, and adds
  one to `i`.

The two can't be one cycle, because a RAM read takes a cycle to answer.
They could overlap: read byte `i + 1` while writing byte `i`. That would
make the copy about a third faster, but the frame budget doesn't need it
([6.15](#615-where-the-cycles-go)), so the simpler loop stays.

### 6.8 Always-on logic, written as expressions

From P2 on, the core needs a lot of always-on logic: adders, comparators,
bit slices. Each is a cell whose inputs are wired with continuous
assignments ([5.2](#52-cells-groups-and-done)). Spelled out, one
comparison takes five lines:

```python
x_swap_cell = m.lt(18, "x_swap")
with m.continuous:
    x_swap_cell.left = rx1
    x_swap_cell.right = rx0
x_swap = x_swap_cell.out
```

So `gpu.py` has small helpers that do exactly that and return the cell's
output. The same comparison becomes:

```python
x_swap = op2("lt", 18, "x_swap", rx1, rx0)    # rx1 < rx0, 18 bits wide
```

| Helper | Makes | Hardware |
|---|---|---|
| `op2(kind, width, name, a, b)` | `add`, `sub`, `lt`, `le`, `gt`, `ge`, `eq`, `and_`, `or_`, `xor`, `lsh`, `rsh` | an adder, comparator, gate or shifter |
| `bits(name, src, width, lo, hi)` | bits `lo` to `hi` of `src` | just wires |
| `pad(name, src, width, new_width)` | `src` with zeros on top | just wires |
| `cat(name, hi, hi_width, lo, lo_width)` | the two side by side, `hi` on top | just wires |
| `not_(name, src, width)` | every bit flipped | inverters |
| `mux(name, width, cond, tru, fal)` | `tru` if `cond` is 1, else `fal` | a multiplexer (Calyx's `std_mux`) |

Every call is one piece of hardware that exists all the time, not a step
that runs. The name is the cell's name in the generated SystemVerilog,
which helps when reading it.

### 6.9 The draw-state commands

The *draw state* ([milestone2.md 4.3](planning/milestone2.md#43-draw-state))
is a handful of registers that later drawing uses. Each command that sets
one is a one-cycle group:

| Command | Group | Does |
|---|---|---|
| `CAMERA` | `set_camera` | `cam_x` = bits 15–0 of `a0`, `cam_y` = bits 31–16 |
| `SET_COLOR` | `set_color` | `pen` = the header's colour (bits 3–0) |
| `PAL` | `set_draw_pal` or `set_screen_pal` | one palette entry ([below](#pal-one-entry-of-a-64-bit-palette)) |
| `PAL_RESET` | `pal_reset` | both palettes to identity; only colour 0 transparent |
| `PALT` | `set_palt` | `transparent` = the header's 16 flag bits |

Transparency only matters to sprites (P4). Until then `PALT` sets a
register nothing reads; the reference model behaves the same.

#### PAL: one entry of a 64-bit palette

A palette is 16 entries of 4 bits in one 64-bit register
([6.5](#65-reset)). `PAL`'s flags say which entry (`c0`, bits 3–0), its new
value (`c1`, bits 7–4) and which palette (bit 8). Changing entry `c0`
means clearing its 4 bits and putting `c1` there:

```
new = (pal AND NOT (0xF << 4·c0)) OR (c1 << 4·c0)
```

For `c0` = 2, `c1` = 9: `0xF << 8` is `0x...0F00`; `NOT` of that is a mask
with a hole where entry 2 is; `9 << 8` is `0x...0900`, which fills the
hole. In `gpu.py` each part is one cell: two shifters (`pal_mask`,
`pal_entry`), an inverter (`pal_hole`), then an AND and an OR per palette.
`4·c0` costs nothing: it is `c0` with two zero bits put underneath
(`cat`), as multiplying by 4 is in binary.

Bit 8 picks the palette with an `if`, between two groups that each write
one register.

### 6.10 The walker: drawing rectangles

The *walker* is the core's one drawing loop. Every drawing command sets up
a *job*, a rectangle on the screen, and runs it. In P2 the walker has two
modes, which are simply the command's own opcode, still in `hdr`:
`RECTFILL` draws every pixel of the job, and `RECT` only those on its edge.
P4 adds sprites and text ([6.11](#611-sprites-and-text-the-walkers-other-modes)).

![Left: a rectangle partly off the left and bottom of the screen; only its on-screen part is visited, row by row, from x_first to x_last and down to y_last. Right: one pixel at odd x replaces the high half of its screen byte and keeps the low half](img/gpu-hw-walker.svg)

#### Positions in offset form

Coordinates in commands are signed 16-bit numbers, and the camera is
subtracted from them, so a screen position can be anything from −65 535 to
65 535. Rather than work with negative numbers, the walker stores every
position *in offset form*: shifted up so that the smallest is still
positive. Then every comparison is an ordinary unsigned one.

Two steps get there:

1. A signed 16-bit coordinate `c` becomes `c XOR 0x8000`. Flipping the top
   bit maps −32 768…32 767 onto 0…65 535 in the same order: −32 768 → 0,
   −1 → `0x7FFF`, 0 → `0x8000`, 32 767 → `0xFFFF`.
2. Position = that + `0x10000` − (the camera, done the same way). This is
   at least 1 and at most `0x1FFFF`, so it fits in 18 bits.

On the screen, column 0 is position `0x10000` and column 127 is `0x1007F`.
The low 7 bits of an on-screen position are the column itself.

#### Setting up the job

`rect_job` writes the rectangle's edges, as positions, into four 18-bit
registers: `ex0`, `ex1` (first and last column) and `ey0`, `ey1` (first and
last row). The corners can come in either order (R1-U2), so each pair is
compared (`x_swap`: is `rx1 < rx0`?), and guarded assignments put the
smaller one in `ex0`:

```python
ex0.in_ = ~x_swap @ rx0
ex0.in_ = x_swap @ rx1
```

A register can have two assignments to its input as long as their guards
(`x_swap` and not `x_swap`) are never true at once. This is how Calyx
writes a choice between two values: a *multiplexer*.

Inside a group, as here, that is safe. Outside a group, on an always-on
wire, it is not: P4 found that the Calyx compiler can lose such a wire's
driver ([6.11](#611-sprites-and-text-the-walkers-other-modes)). Always-on
choices use the `mux` helper instead ([6.8](#68-always-on-logic-written-as-expressions)).

#### Clipping

The job may be partly or wholly off the screen. `job_visible` is a wire,
true when some part is on it: `ex0 ≤ 0x1007F`, `ex1 ≥ 0x10000`, and the
same for the rows. If it is false, the command is finished.

Otherwise `walk_start` works out the part to visit, in four 8-bit registers:
`x_first` is 0 if the job starts left of the screen, else the low bits of
`ex0`; `x_last` is 127 if it ends right of the screen, else the low bits of
`ex1`; the same for rows, with the row counter `py` starting at the first
row. Pixels off the screen are never visited, so they cost no time: a
rectangle from −32 768 to 32 767 takes no longer than one the size of the
screen.

`RECT` still decides its edges from the unclipped `ex0`…`ey1`: a rectangle
whose left edge is off the screen has no left edge to draw.

#### The loops

```python
walk = if job_visible: [
    walk_start,
    while py <= y_last: [
        row_start,                                # px = x_first
        while px <= x_last: static_seq(pix_read, pix_write),
        row_next,                                 # py = py + 1
    ],
]
```

`px` and `py` are 8 bits: they count up to 128, one past the last column or
row, which ends the loop.

#### One pixel

Everything a pixel needs is always-on logic computed from `px`, `py` and
the draw state, ready before the pixel's first step:

- **Drawn or not**: the wire `draw` is `is_rectfill OR (is_rect AND
  on_edge)`. `on_edge` compares the pixel's position with the four edges
  (`px` is turned back into a position by putting `0x100` above its 8
  bits: `0x10000 + px`).
- **Colour**: the draw palette shifted right by 4 · `pen`; its low 4 bits
  are the colour to draw (`pal_lookup`, `pix`).
- **Address**: a screen byte holds two pixels, so its address is
  `0x6000 + 64 · y + x / 2`. In bits that is three fixed bits `011`
  (`0x6000`), then the 7 bits of `y`, then bits 6–1 of `x`: three `cat`s,
  no adder.
- **The new byte**: for even `x`, the old byte's high half and the colour
  in the low half; for odd `x`, the other way round (`with_lo`, `with_hi`).

Then two one-cycle steps, as in `FLIP`:

1. `pix_read`: ask VRAM for the byte.
2. `pix_write`: write back `with_hi` or `with_lo`, whichever `x` needs, and
   move `px` on. VRAM's `read_data` now holds the old byte
   ([4.3](#43-the-ram)), so the new byte is right in this cycle. If `draw` is
   0, `content_en` and `write_en` stay low, and nothing changes.

### 6.11 Sprites and text: the walker's other modes

`SPR` draws a block of sprites from the *sprite sheet*, a 128 × 128-pixel
picture at VRAM `0x0000` holding 256 sprites of 8 × 8. `GLYPH` draws one
character of the font at `0x5600`. Both are walker jobs, like a rectangle:
the job's edges say where on the screen, and the walker visits its
on-screen pixels in the same loops. What changes is where each pixel's
colour comes from, and whether it is drawn.

![Left: sprite 17 sits at column 8, row 8 of the sheet; its pixels are read left to right, or right to left when flipped; the source byte's address comes from sheet_x and sheet_y. Right: the three one-cycle steps of a sprite pixel: ask for the source byte, ask for the screen byte while the source byte arrives and is kept, then write the screen byte back](img/gpu-hw-sprite.svg)

#### Setting up the job

`spr_job` writes the edges from the screen position and the block's size
(`w`, `h` sprites, so 8w × 8h pixels), and two more registers:
`src_x0`, `src_y0`, the sheet pixel the job's top-left pixel comes from.
Sprite `n` starts at column 8 × (`n` % 16) and row 8 × (`n` / 16) (R1-U7), which
in bits is just `n`'s low and high 4 bits with three zero bits below each.
With `flip_x` set, the job's first column comes from the block's far edge
instead: `src_x0` + 8w − 1. Rows the same with `flip_y`.

`glyph_job` writes an 8 × 8 job's edges and nothing else: the character
code stays in `a0`.

#### Where a pixel's colour comes from

All always-on, from `px` and `py` like the rectangle's logic:

- `dx`, `dy`: how far the pixel is from the job's left and top edges.
- `sheet_x` = `src_x0` + `dx`, or `src_x0` − `dx` when flipped (a `mux`
  between an adder and a subtractor). `sheet_y` the same.
- The source byte's address: for a sprite, `64 × sheet_y + sheet_x / 2`
  (bits again, no adder); for a glyph, `0x5600 + 8 × code + dy`, the
  font's row for this pixel. `src_addr` picks one with a `mux`.
- The colour: a sheet byte holds two pixels, so `sprite_col` is its high
  half for odd `sheet_x`, else its low half. For a glyph, the colour is the
  pen, as for rectangles.

The colour then goes through the draw palette, as before.

**Drawn or not.** The `draw` wire gains two more cases:

```python
draw.in_ = (is_rectfill | (is_rect & on_edge) |
            (sprite_mode & ~off_sheet & ~is_transparent) |
            (is_glyph & glyph_bit)) @ cb.HI
```

- `off_sheet`: `sheet_x` or `sheet_y` is 128 or more. A block can run
  past the sheet's right or bottom edge; those pixels are not drawn,
  as in the reference model. `sheet_x` is 12 bits wide so a block 255 sprites wide still
  can't wrap round to the sheet's start.
- `is_transparent`: the `PALT` register's bit for the sprite's own colour.
  Colour `c` is bit 15 − `c` (R1-U5), so the register is shifted left by
  `c` and bit 15 tested. The test uses the colour *before* the draw
  palette, as PICO-8 does.
- `glyph_bit`: bit `dx` of the font row, bit 0 being the left pixel.

#### One pixel, three steps

A sprite or glyph pixel needs a byte from VRAM before it can know its
colour, so the walker adds a step in front:

1. `pix_src`: ask VRAM for the source byte.
2. `pix_read`: ask for the screen byte. VRAM's `read_data` now holds the
   source byte; store it in `src_byte`.
3. `pix_write`: as before. The colour comes from `src_byte`, the old screen
   byte from `read_data`.

VRAM has a single port, so the two reads can't happen in the same cycle.
Rectangles don't need the source byte, so the row loop picks between two
pixel bodies:

```python
cb.if_(needs_src.out,
       cols(cb.static_seq(pix_src, pix_read, pix_write)),
       cols(cb.static_seq(pix_read, pix_write)))
```

With the loop's test, that is 4 cycles a sprite pixel and 3 a rectangle
pixel ([6.15](#615-where-the-cycles-go)). A glyph reads its font row again
for every pixel, though it is the same byte for all 8 pixels of a row:
keeping one pixel path for both modes is simpler, and text costs little.

#### A compiler bug, and a check for it

The first version of this section wrote its always-on choices the way
`rect_job` does: a wire with two guarded assignments,

```python
sheet_x.in_ = flip_x @ sheet_x_back
sheet_x.in_ = ~flip_x @ sheet_x_fwd
```

Every sprite came out in the colours of the sheet's first column. In the
generated SystemVerilog, `sheet_x` was read but nothing drove it, so it
was always 0. The Calyx compiler had removed the wire's assignments while
simplifying the design. Groups' guarded assignments, which it handles
differently, were unaffected.

Two fixes followed:

- Every always-on choice is a `std_mux` cell, through the `mux` helper. A
  mux has one output, always driven; there is nothing to lose.
- [`cmake/check_calyx_sv.py`](../cmake/check_calyx_sv.py) runs on every
  build. It lists each `std_wire` in the generated SystemVerilog and fails
  the build if one is read (`NAME_out`) but never driven (`assign
  NAME_in = ...`). It was tested by deleting one wire's driver from a copy
  of the output.

### 6.12 MAP: one sprite per cell

The *map* is 128 × 32 cells at VRAM `0x2000`, one byte each: the sprite
number to draw there, 0 meaning empty. `MAP` draws a block of cells, from
cell (`cx`, `cy`), `w` × `h` cells in size, at a screen position. Its
loop runs the walker once per cell, as an 8 × 8 sprite job.

**Which cells.** Cells outside the map are never visited. `cell_range`
works out the first and last column: the larger of `cx` and 0, the
smaller of `cx + w − 1` and 127; rows the same, up to 31. Cell
coordinates use the offset form ([6.10](#610-the-walker-drawing-rectangles)),
so cell 0 is `0x8000`. A size of 0 or less, or a block wholly off the map,
gives no cells (`map_any` is false).

**The loops.** Four registers hold the current cell (`mcx`, `mcy`) and
its screen position (`mpx`, `mpy`). Moving one cell right adds 1 to `mcx`
and 8 to `mpx`:

```python
draw_map = if map_any: [
    map_rows_start,
    while mcy <= my_last: [
        map_row_start,
        while mcx <= mx_last: [
            if cell_visible: [
                static_seq(map_ask, map_take),           # cell_n = map byte
                if layers_set: static_seq(flags_ask, flags_take),
                if cell_drawn: [cell_job, walk],
            ],
            map_cell_next,
        ],
        map_row_next,
    ],
]
```

- `cell_visible`: some of the cell's 8 × 8 pixels are on the screen. A
  cell off the screen is skipped before its byte is read, which saves time
  and changes nothing.
- `map_ask`, `map_take`: read the cell's byte into `cell_n`, the same
  two-step read as everywhere else. Its address is `0x2000 + 128 × y + x`:
  bits again.
- With a layer mask in the header's flags, also read the sprite's flags
  byte (VRAM `0x3000 + n`).
- `cell_drawn`: `cell_n` is not 0 and, with a mask, the flags share a bit
  with it.
- `cell_job` sets up the sprite job: edges from `mpx`, `mpy`, and
  `src_x0`, `src_y0` from `cell_n`, never flipped. Then the same `walk`
  as `SPR`'s.

`mpx` and `mpy` are 21 bits, not 18: a block can start tens of thousands
of cells left of the map, and its first visited cell's screen position is
the screen position plus 8 × the cells skipped.

### 6.13 VRAM_WRITE: bytes from the command FIFO

`VRAM_WRITE` is how the CPU fills VRAM: the font, sprites and map at
start-up. Its words are the address, the length in bytes, then the bytes,
packed four to a word, first byte in bits 7–0. It is the one command whose
argument count is not fixed: the SDK sends up to 253 data words in one
command.

The command reader ([6.2](#62-reading-a-command)) takes only the address
and the length (into `a0` and `a1`); the data words stay in the FIFO for
the command itself to take, one at a time, so they need no registers of
their own.

1. **Check the length.** It must fit in the data words the command carries:
   `length ≤ (count − 2) × 4`. If not, the command is an error, as in the
   reference model: `errors` goes up and nothing is written. This is known
   before any data word is taken, so a bad command never writes half its
   bytes. (`× 4` is two zero bits put underneath, as in
   [6.9](#69-the-draw-state-commands).)
2. **`mem_start`** puts the address (its low 16 bits: addresses wrap at
   64 KB) in `mem_addr`, and the length in `mem_left`.
3. **While bytes are left**: `vw_take` waits for the next data word and
   takes it into `data`, exactly as `read_arg` does, and sets `bk`, the
   bytes done from this word, to 0. Then, while bytes are left and `bk` is
   not 4, the static group `vw_byte` writes `data`'s low byte to VRAM, and
   in the same cycle shifts `data` right by 8 so the next byte comes down,
   moves the address on and counts one byte done.

Words after the last needed one (a command may carry more than its length
needs) are left in the FIFO for `drop_word` to throw away, as for any
command.

### 6.14 VRAM_READ: bytes into the read-back FIFO

`VRAM_READ` is the one way data comes back from the GPU: its address and
length say which bytes, and the GPU packs them four to a word, the same
way round as `VRAM_WRITE`, into the read-back FIFO. The SDK uses it for
`mget`, reading one byte of the map.

One read may ask for at most 4 096 bytes, which is exactly what the
read-back FIFO holds. The core checks this first (`read_ok`); a longer read
is a malformed command, so it adds one to `errors` and sends nothing. (The
SDK's `pf8g_vram_read` splits longer reads into pieces.)

It shares `mem_addr`, `mem_left`, `data` and `bk` with `VRAM_WRITE`. For
each word:

1. `vr_word_start` clears `data` and `bk`.
2. While bytes are left and `bk` is not 4, two static steps, like a pixel's
   ([6.10](#610-the-walker-drawing-rectangles)): `vr_ask` asks VRAM for
   the byte at `mem_addr`; `vr_take` ORs it into `data` at bits `8·bk`
   upward, and moves the address, the count and `bk` on.
3. `vr_push` puts `data` into the read-back FIFO, waiting while the FIFO is
   full.

`vr_push` waits the same way `read_header` does: a 1-bit register,
`pushed`, is written only when the FIFO has room (`~rb_full`), and its
`done` ends the group. While the CPU doesn't read, the FIFO stays full and
the GPU stays in `vr_push`. This is *back-pressure*: a full queue slows
down whoever fills it, so nothing is ever lost. The reference model does
something different here ([7.2](#72-the-lockstep-test-bench)).

The FIFO's own push input is also guarded: `pf8_fifo` ignores a push while
it is full ([4.2](#42-the-command-fifo)). So the core could drive
`rb_push` high all the time and nothing would go wrong; what must wait for
room is moving on to the next word.

### 6.15 Where the cycles go

*Measured* in the tests:

| | Cycles | At 100 MHz | Per byte or pixel |
|---|---|---|---|
| `FLIP` | 24 593 | 0.25 ms | 3 per byte |
| `CLS` | about 16 400 | 0.16 ms | 2 per byte |
| `RECTFILL`, the whole screen | 50 328 | 0.50 ms | 3 per pixel, plus 3 per row |
| `RECTFILL`, one pixel | 36 | | |
| `SPR`, one 8 × 8 sprite | 352 | | |
| `SPR`, 128 × 128 pixels | 66 712 | 0.67 ms | 4 per pixel, plus about 9 per row |
| `GLYPH`, one character | 352 | | |
| `MAP`, a screenful (16 × 16 cells) | 87 962 | 0.88 ms | about 344 per cell |
| `MAP` cell skipped (off the screen, or not in the layer mask) | | | about 4–10 per cell |
| `VRAM_WRITE` | about 15 per data word | | about 4 per byte |
| `VRAM_READ` | about 21 per word; 34 for one byte | | about 5 per byte |
| Other commands (reading, checking, choosing, one-cycle groups) | about 12–16 | | |

Each pass of a `while` loop costs one cycle on top of its body: one to test
the condition. That is why `CLS`, a one-cycle body, takes 2 cycles a byte,
`FLIP`'s and the walker's two-cycle bodies take 3, and a sprite
pixel's three-cycle body 4. The VRAM commands
add, for each word, a few cycles to take it from or put it into a FIFO
and to test the outer loop. They run rarely: uploads at start-up and
one-byte `mget`s.

A frame at 60 fps is 1 666 666 cycles. `CLS` plus `FLIP` use 2.5% of it;
filling the whole screen once more adds 3%, and a screenful of map 5%.
The game itself (*measured*, [7.1](#the-game)) keeps the GPU busy for
145 759 cycles in an average frame, 8.7% of it, and 179 581 in its busiest
frame of play, 10.8%. Its first frame, which also uploads the sprite sheet,
map and font, takes 226 985, 13.6%.

## 7. Testing

![The test bench sends each command trace to both the simulated GPU and the C reference model, and compares them at every FLIP](planning/img/m2-gpu-sim.svg)

The GPU is right when it does exactly what the C reference model
([`refmodel/pf8ref.c`](../refmodel/pf8ref.c)) does with the same words. The
reference model is the one the game already runs on in M1, so it is
known to draw the game correctly.

### 7.1 Traces

A *trace* is a file of command words, 4 bytes each, little-endian: the
same format the desktop runtime records with `--record-trace`.
[`hw/gpu/tests/traces.c`](../hw/gpu/tests/traces.c) writes the test traces
by calling the SDK's own functions (`pf8g_cls`, `pf8g_flip`, ...), so the
words are exactly what a game would send. For malformed commands it writes
headers by hand.

The traces so far:

| Trace | What it checks |
|---|---|
| `flip_empty` | A `FLIP` with nothing drawn |
| `cls` | `CLS` in each of the 16 colours, each followed by `FLIP` |
| `reset` | `RESET` between frames changes no pixels |
| `malformed` | Unknown opcodes and wrong argument counts are skipped and counted, and the commands after them still run |
| `rect` | Inclusive corners (R1-U1), reversed corners (R1-U2), one-pixel and one-pixel-wide shapes, both halves of a byte |
| `rect_clip` | Rectangles partly or wholly off each side of the screen (R1-U8), up to the full 16-bit range |
| `camera` | The camera moving every shape, including values that push positions past 16 bits |
| `palette` | Draw and screen palettes, every entry, `PAL_RESET`, `PALT`, `RESET` |
| `rect_random` | 8 frames of rectangles, camera and palette changes from a fixed pseudo-random sequence |
| `vram_write` | Uploads of every length 0–9 at even and odd addresses; wrapping at 64 KB; address bits above 16; the largest single command; an upload the SDK splits |
| `vram_bad` | Lengths that don't fit their data words are errors and write nothing; extra data words are skipped |
| `vram_read` | Read-backs of every length 0–9 at even and odd addresses; wrapping; two 4 KB reads back to back; a read the SDK splits; reads over 4 KB are errors; the SDK's `mget` |
| `spr` | Sprite numbers, blocks of sprites, both flips, blocks running off the sheet's right and bottom edges, partly off each screen edge, the largest blocks far away, the camera, transparency masks, the draw palette after the transparency test |
| `glyph` | The SDK's font and `pf8g_print`, all 256 character codes, colours, the draw palette, the camera, the screen's edges |
| `map` | A screenful; blocks running off the map's edges or starting left of it; sizes of 0 and less; the whole map mostly off the screen; each layer mask bit; the camera, transparency and the draw palette |
| `draw_random` | 6 frames of 50 random drawing commands each: sprites, text, map, rectangles and draw-state changes |
| `costs` | Not a check of anything new: each frame does one kind of drawing, so `-v` measures it ([6.15](#615-where-the-cycles-go)) |
| `fuzz_1` … `fuzz_100` | Random commands, one trace per seed: see [below](#random-traces) |
| `game` (tests `gpu_game`, `gpu_game_full`) | The game's whole recorded play-through: see [below](#the-game) |
| `vram_read` with `-r 40` (test `gpu_vram_read_slow`) | The same, with the bench reading only every 40 cycles, so the read-back FIFO fills and the GPU must wait |

#### Random traces

Hand-written traces test the cases someone thought of. Random traces test
the rest. `fuzz_<seed>` is 8 frames of 150 commands chosen by a
pseudo-random generator started from the seed, so the same seed always
gives the same trace, and a failure can be rerun.

- Most commands are well formed, with random flags and arguments.
  Coordinates are usually near the screen, sometimes at the 16-bit
  extremes; sprite blocks are usually small, sometimes 255 × 255.
- About 1 in 20 is malformed: a random opcode, argument count and
  arguments.
- About 1 in 20 reads or writes VRAM, with lengths that fit, lengths
  exactly one byte too long, and random ones.

Because the reference model decides what is right, a random trace needs no
expected answer: the GPU only has to agree with the model.

Boundary values must be common for this to work. At first, a `VRAM_READ`
exactly one byte too long was rare, and a GPU that allowed 4 097 bytes
passed every seed. Now half of the too-long reads are exactly one over.

Seeds 1–4 run on every build; 5–100 are labelled `long`
([7.3](#73-running-the-tests)). Those four seeds alone catch all 16 bugs
tried against them ([7.2](#72-the-lockstep-test-bench)).

#### The game

The last trace is the game itself. M1 recorded a play-through as an input
log, `tests/replays/hedgehog.log`: the buttons pressed, frame by frame,
over 948 frames. Every build replays it with the desktop runtime, headless, on the
reference model, and saves every command word the game sends
(`--record-trace`). That is `game.trace`, about 700 KB.

- `gpu_game` runs its first 120 frames on every build (16 s).
- `gpu_game_full`, labelled `long`, runs all 948 (about 2 minutes). Then
  it checks the frames the GPU displayed against M1's stored hashes of
  the game's frames, `tests/replays/hedgehog.hashes`, with
  `pf8frame check`. So the GPU draws exactly what the game drew in M1.
- Both fail if any frame keeps the GPU busy for more than 1 666 666 cycles,
  a 60 fps frame at 100 MHz (`gpu_tb -b`).

### 7.2 The lockstep test bench

[`gpu_tb.cpp`](../hw/gpu/tb/gpu_tb.cpp) links the Verilator model of
`pf8_gpu` and the C reference model into one program:

1. Hold `reset` for a few cycles, then wait for `idle`.
2. For each command in the trace, push its words into the GPU's FIFO
   (one per cycle, waiting while `cmd_full` is high) and give the same
   words to the reference model.
3. Before a `FLIP`, wait for `idle`, so the `FLIP` can be timed alone.
4. After a `FLIP` or `VRAM_READ`, wait for `idle` again, then compare: all
   64 KB of VRAM, the display buffer, the display palette, `errors` and
   `flips`.
5. Every cycle, act as the CPU on the read-back FIFO: if there is a word,
   take it and check it against the reference model's next read-back
   word.
6. At the end of the trace, compare once more and print the cycle counts.

**The one place the bench helps the reference model.** The model runs a
command all at once, the moment its last word arrives, and its read-back
queue holds 1 024 words. One `VRAM_READ` fits, but two back to back would
overflow it, which the model counts as an error, while the GPU waits for
the CPU instead ([6.14](#614-vram_read-bytes-into-the-read-back-fifo)). So
the bench passes words to the model through a queue of its own, in order,
and holds back a `VRAM_READ` (and everything after it) until the model's
read-back queue is empty: the model then waits just as the GPU does.

It reads the GPU's memories directly from the Verilator model
(`top.rootp->pf8_gpu__DOT__vram__DOT__mem`: the instance path, with `.`
written `__DOT__`), which is what the `public_flat_rw` comment in
[4.3](#43-the-ram) allows.

To check that the bench catches mistakes, bugs were put in on purpose and
the tests run, then the bugs taken out again:

| Bug put in | Tests that failed |
|---|---|
| `CLS` shifts the colour by 3, not 4 | `cls`, `reset`, `malformed` |
| The screen ends at column 128, not 127 | `rect_clip` |
| Reversed corners not swapped in x | `rect`, `rect_random` |
| `RECT` tests its top edge where its bottom should be | `rect`, `rect_clip`, `camera`, `rect_random` |
| Pixels coloured through the screen palette, not the draw palette | `palette`, `rect_random` |
| `VRAM_WRITE`'s length check allows one word too many | `vram_bad` |
| Read-back bytes packed in the wrong place | `vram_read`, `gpu_vram_read_slow` |
| Byte addresses step by 2 | `vram_write`, `vram_bad`, `vram_read`, `gpu_vram_read_slow` |
| `VRAM_READ` moves on without waiting for room | `gpu_vram_read_slow`: words were lost |
| `VRAM_READ` allows 4 097 bytes | `vram_read`, `gpu_vram_read_slow` |
| `SPR` ignores `flip_x` (or `flip_y`) | `spr`, `draw_random` |
| Transparency ignored | `spr`, `map`, `draw_random` |
| Pixels off the sheet drawn | `spr`, `draw_random` |
| The sheet byte's two halves swapped | `spr`, `map`, `draw_random` |
| A glyph's font bits read right to left | `glyph`, `draw_random` |
| `MAP` skips cells partly off the screen's left edge | `map`, `draw_random` |
| `MAP` draws sprite 0 (empty cells) | `map`, `draw_random` |
| `MAP` ignores the layer mask | `map`, `draw_random` |

Then 16 bugs were tried against only the four quick random seeds
(`fuzz_1` to `fuzz_4`), with no hand-written trace: 14 from the table
above, and two new ones (`VRAM_WRITE` accepting a single argument word,
and its length check allowing one byte too many). All 16 were caught.

One bug that was tried did *not* fail any test: driving `rb_push` high
without checking `rb_full`. That is not a bug, because the FIFO ignores a
push while full ([6.14](#614-vram_read-bytes-into-the-read-back-fifo)).

### 7.3 Running the tests

From the repository root, after `scripts/setup.sh` has built Calyx:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug -L gpu        # only the GPU tests
```

Each test is named `gpu_<trace>`. The 96 random seeds labelled `long` are
skipped by `ctest --preset debug`; run them with
`ctest --preset debug-long` (about 30 s on 8 cores). To see the cycle counts, run one by hand:

```sh
build-debug/hw/gpu/gpu_tb_obj/gpu_tb build-debug/hw/gpu/traces/cls.trace
```

```
power-on: 9 cycles
16 frames match, 0 read-back words match, 0 errors counted
busy cycles per frame: avg 40993, max 40993 (FLIP avg 24593, max 24593)
655931 cycles simulated, 655896 of them busy
```

The last line counts every simulated cycle, busy or idle; the bench is
idle only while it hands the GPU its next words.

Options: `-n <frames>` stops after that many `FLIP`s; `-o <prefix>` names
the files written on a failure; `-f <file>` writes every frame the GPU
displays, to look at with `pf8frame png` ([7.4](#74-when-a-test-fails));
`-r <cycles>` reads a read-back word only every that many cycles;
`-b <cycles>` fails if a frame keeps the GPU busy for more than that many
cycles. If the
read-back FIFO ever filled, it also prints for how many cycles. `-v`
prints each frame's busy cycles, and how many of them were the `FLIP`:

```sh
build-debug/hw/gpu/gpu_tb_obj/gpu_tb build-debug/hw/gpu/traces/costs.trace -v
```

```
frame 4: 112555 busy cycles, FLIP 24593
```

Frame 4 of `costs` is a screenful of map, so the map itself took
112 555 − 24 593 = 87 962 cycles.

### 7.4 When a test fails

The bench prints the first differences it finds, like this:

```
frame 1: vram[0x6000] hw 0x09 ref 0x11
```

That is: after the second `FLIP`, VRAM byte `0x6000` (the top-left two
pixels) is `0x09` in the hardware and `0x11` in the reference model. It
also writes the two displayed frames, `<prefix>.hw.frames` and
`<prefix>.ref.frames`. Under ctest the prefix is
`build-debug/hw/gpu/fail_<trace>`. To look at them:

```sh
build-debug/tools/pf8frame png build-debug/hw/gpu/fail_cls.hw.frames 0 hw.png 4
build-debug/tools/pf8frame png build-debug/hw/gpu/fail_cls.ref.frames 0 ref.png 4
```

## 8. On the FPGA

Everything so far ran in simulation. P7 builds the same SystemVerilog for
the KV260's chip with Vivado, to answer two questions before any board
work: does the GPU fit, and can it run at 100 MHz? Nothing is loaded onto
the board yet; that is milestone 4.

### 8.1 What Vivado does

[`hw/gpu/fpga/build.sh`](../hw/gpu/fpga/build.sh) runs Vivado in batch
mode on [`build.tcl`](../hw/gpu/fpga/build.tcl), which takes four steps:

1. **Synthesis** (`synth_design`) turns the SystemVerilog into the chip's
   parts: LUTs, flip-flops and block RAMs. It also deletes logic whose
   result nothing uses.
2. **Optimisation** (`opt_design`) simplifies that netlist.
3. **Placement** (`place_design`) picks a spot on the chip for each part.
4. **Routing** (`route_design`) connects them through the chip's wiring.

It builds the GPU *out of context*: alone, as a block that will later sit
inside a bigger design. Its ports become loose wires, not chip pins, and
Vivado warns that it can't time them exactly (the `HD.PARTPIN_LOCS`
warnings in `vivado.log`). One constraint gives the clock: 10 ns, 100 MHz.
The whole run takes about 2 minutes.

```sh
cmake --build --preset debug     # makes build-debug/hw/gpu/gpu_core.sv
hw/gpu/fpga/build.sh             # reports in build-fpga/gpu/
```

```
PF8: worst setup slack 2.917 ns at 10 ns (100 MHz)
| CLB LUTs                   | 3141 | ... | 117120 |  2.68 |
| CLB Registers              |  890 | ... | 234240 |  0.38 |
| Block RAM Tile             |   18 | ... |    144 | 12.50 |
```

### 8.2 How big it is

| Part | Used | Of the chip | Where |
|---|---|---|---|
| LUTs as logic | 2 181 | 1.9% | the core 1 890; the FIFOs' pointers and flags the rest |
| LUTs as memory | 960 | 1.7% of those that can be | the two FIFOs |
| Flip-flops | 890 | 0.4% | the core's registers, 804 |
| Block RAM tiles | 18 | 12.5% | VRAM 16, display buffer 2 |
| DSP blocks, UltraRAM | 0 | | |

The core's largest parts are not its adders but its control: the state
machines Calyx builds from `seq`, `while` and `if` (`fsm`, `fsm0`: about
500 LUTs), and the multiplexers in front of registers written by many
groups (`hdr`, `a0`: about 500).

**The FIFOs are not in block RAM.** A block RAM answers one cycle after it
is asked ([4.3](#43-the-ram)). Our FIFO shows its oldest word *without* a
clock edge (first-word fall-through, `assign pop_data = mem[rd]`), so
Vivado builds it from LUTs used as small memories, *LUTRAM* (also called
distributed RAM), which can be read at once. That costs 960 LUTs, under 1%
of the chip, and saves two block RAMs. A FIFO with a one-cycle read and a
word held ready in a register would fit block RAM; it isn't needed.

**The display buffer was deleted at first.** The GPU writes it, but nothing
reads it until scanout is added in M4, so synthesis removed it as unused:
the first build had 16 block RAMs, not 18. The attribute
`(* dont_touch = "true" *)` on its instance in
[`pf8_gpu.sv`](../hw/gpu/rtl/pf8_gpu.sv) tells Vivado to keep it.
Verilator ignores the attribute.

### 8.3 How fast it can run

After routing, Vivado knows how long every path from one register (or RAM
output) to the next takes. *Slack* is how much time a path has to spare
within the clock period: positive means it makes it. The worst path has
2.917 ns to spare out of 10, so it takes about 7.1 ns, and the GPU could
run at about 1000 / 7.1 ≈ 141 MHz.

That path is the pixel write ([6.10](#610-the-walker-drawing-rectangles)),
in `pix_write`: VRAM's `read_data` (the old screen byte) goes through the
logic that replaces one half, and back into VRAM's `write_data`, all in
one cycle. Half of its 6.5 ns is the block RAMs themselves: 64 KB is 16 of
them, and Vivado chains their outputs together, so the byte passes
through up to 7 of them on its way out.

At 100 MHz the game's busiest frame uses 13.6% of the frame time
([6.15](#615-where-the-cycles-go)); at 141 MHz it would be less still.

## Appendix A. Glossary

| Term | Meaning |
|---|---|
| Bitstream | The file that configures an FPGA's wiring |
| Distributed RAM, LUTRAM | Small memories built from LUTs; read without waiting for a clock edge |
| Back-pressure | A full queue making whoever fills it wait, so nothing is lost |
| Bus | A signal several bits wide, such as a 32-bit word |
| Calyx | A language for hardware that separates the steps (groups) from their order (control); compiles to SystemVerilog |
| calyx-py | Calyx's Python library, used to write `gpu.py` |
| Cell | A piece of hardware in Calyx: a register, adder, comparator or memory |
| Clock | The signal whose rising edges step every register forward |
| Combinational logic | Logic with no registers: its outputs follow its inputs within the cycle |
| Comb group | A Calyx group with no `done`, used to compute a condition |
| Cycle | The time between two rising clock edges; 10 ns at 100 MHz |
| Draw state | Registers that drawing commands use: camera, colour, palettes, transparency |
| FIFO | First in, first out: a queue |
| First-word fall-through | A FIFO whose oldest word is on its output before it is popped |
| FPGA | Field-programmable gate array: a chip whose wiring is loaded from a file |
| Glyph | One character of the font: 8 rows of 8 bits in VRAM |
| Group | A Calyx step: assignments that take effect while it runs, and a `done` |
| Fmax | The fastest clock a design can run at: the period minus the worst slack, inverted |
| Instantiate | Place a copy of a module in a design and connect its ports |
| Job | A walker's task: a rectangle on the screen and a mode |
| Map | 128 × 32 cells in VRAM, each a sprite number; `MAP` draws a block of them |
| Multiplexer | Hardware that picks one of several values; in Calyx, a `std_mux` cell, or guarded assignments to one input inside a group |
| Out of context | Built alone, as a block for a larger design: its ports are not chip pins |
| Offset form | A number shifted up so it is never negative, letting unsigned comparisons order signed values |
| Port | A module's input or output; or one access path into a memory |
| Sprite sheet | The 128 × 128-pixel picture at VRAM `0x0000` that sprites are cut from: 256 of 8 × 8 |
| Register | Storage that takes a new value only at a clock edge |
| Read-back FIFO | The queue `VRAM_READ`'s words wait in for the CPU |
| Place and route | Choosing where each part sits on the chip, then wiring them |
| Rising edge | The moment the clock goes from 0 to 1 |
| Slack | Time a path has to spare in one clock period; negative means it is too slow |
| State machine | A register holding the current step, and logic choosing the next |
| Static group | A Calyx group with a fixed length in cycles |
| Synthesis | Turning SystemVerilog into the chip's parts: LUTs, flip-flops, block RAMs |
| Test bench | The program that drives a design's inputs and checks its outputs in simulation |
| Trace | A file of GPU command words |
| Verilator | Turns SystemVerilog into a fast C++ simulation |
| Vivado | AMD's tool that builds a design for their FPGAs |
| Walker | The GPU's shared drawing loop, which visits each pixel of a job |

## Appendix B. Files

| File | What it is |
|---|---|
| [`hw/gpu/rtl/pf8_gpu.sv`](../hw/gpu/rtl/pf8_gpu.sv) | The GPU's top module ([4.4](#44-the-top-module)) |
| [`hw/gpu/rtl/pf8_fifo.sv`](../hw/gpu/rtl/pf8_fifo.sv) | The command FIFO ([4.2](#42-the-command-fifo)) |
| [`hw/gpu/rtl/pf8_ram.sv`](../hw/gpu/rtl/pf8_ram.sv) | VRAM and the display buffer ([4.3](#43-the-ram)) |
| [`hw/gpu/core/gpu.py`](../hw/gpu/core/gpu.py) | The Calyx core ([section 6](#6-the-core-part-by-part)) |
| [`hw/gpu/core/pf8cmd.py`](../hw/gpu/core/pf8cmd.py) | Reads opcodes and constants from `pf8g_cmd.h` |
| [`hw/gpu/tb/gpu_tb.cpp`](../hw/gpu/tb/gpu_tb.cpp) | The lockstep test bench ([7.2](#72-the-lockstep-test-bench)) |
| [`hw/gpu/tb/gpu_check.h`](../hw/gpu/tb/gpu_check.h) | Its comparisons with the reference model, shared since M3 with the console's bench ([console guide, 9.1](console-hardware.md#91-the-test-bench)) |
| [`hw/gpu/tests/traces.c`](../hw/gpu/tests/traces.c) | Writes the test traces ([7.1](#71-traces)) |
| [`hw/gpu/CMakeLists.txt`](../hw/gpu/CMakeLists.txt) | Build steps and tests |
| [`hw/gpu/fpga/build.sh`](../hw/gpu/fpga/build.sh), [`build.tcl`](../hw/gpu/fpga/build.tcl) | The Vivado build check ([section 8](#8-on-the-fpga)) |
| [`hw/gpu/tests/game_full.cmake`](../hw/gpu/tests/game_full.cmake) | The whole game on the GPU, then its frames against M1's hashes ([7.1](#the-game)) |
| [`cmake/Calyx.cmake`](../cmake/Calyx.cmake) | The Calyx and Verilator build functions ([5.5](#55-calyx-py-and-the-build-steps)) |
| [`cmake/check_calyx_sv.py`](../cmake/check_calyx_sv.py) | Fails the build if Calyx's output reads a wire nothing drives ([6.11](#611-sprites-and-text-the-walkers-other-modes)) |
