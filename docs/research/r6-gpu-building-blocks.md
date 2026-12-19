# R6: GPU building blocks in Calyx

Status: research complete for what can be tested without Vivado
([M2-I4](#9-not-yet-answered) waits for it). Feeds milestone M2 (the GPU
subset in simulation), which is designed from these results.

**Provenance and status labels used in this document**

- *From user*: decided by the project owner.
- *From Claude*: proposed by Claude during research; not decided until the
  user agrees.
- *Measured*: seen in an experiment in this document.
- *Assumed*: we are proceeding on it but might change our minds.
  *Tentative*: a leaning, not yet agreed. *Open*: not decided.

## Contents

- [1. Question and short answer](#1-question-and-short-answer)
- [2. Decisions this research starts from](#2-decisions-this-research-starts-from)
- [3. Tools and how the experiments run](#3-tools-and-how-the-experiments-run)
- [4. Our two building blocks](#4-our-two-building-blocks)
  - [4.1 The FIFO](#41-the-fifo)
  - [4.2 The RAM](#42-the-ram)
- [5. Reading commands from the FIFO (M2-I1)](#5-reading-commands-from-the-fifo-m2-i1)
- [6. Choosing between commands (M2-I2)](#6-choosing-between-commands-m2-i2)
- [7. Cycles per pixel (M2-I2)](#7-cycles-per-pixel-m2-i2)
  - [7.1 What a frame of the game costs](#71-what-a-frame-of-the-game-costs)
- [8. Tool and simulation speed (M2-I3)](#8-tool-and-simulation-speed-m2-i3)
- [9. Not yet answered](#9-not-yet-answered)
- [10. What this means for M2](#10-what-this-means-for-m2)
- [11. Open questions](#11-open-questions)
- [Appendix A. Experiment details](#appendix-a-experiment-details)

## 1. Question and short answer

**Question:** before designing M2, does the GPU's plumbing work in
Calyx, and what do its basic operations cost? Three investigations from
[milestone 2](../planning/milestone2.md#5-investigations-carried-in):

- **M2-I1:** can Calyx read command words from a FIFO that sits outside
  it and may be empty?
- **M2-I2:** how many cycles does it take to pick the right command, and
  to draw a pixel into the 4-bit screen?
- **M2-I3:** how long do Calyx and Verilator take on a GPU-sized design,
  and how fast does it simulate?

**Short answer** (*measured*, every experiment checked its results
against the same work done in C):

- **Yes, the FIFO connection works.** Calyx waits for a word, takes it and
  pops it, once per word, whatever the gaps between words. It costs 4 cycles
  per word at best ([5](#5-reading-commands-from-the-fifo-m2-i1)).
- **Choosing among 16 commands costs about 2 cycles**, if each test is a
  plain wire. Written the textbook Calyx way, with a condition group per
  test, it costs 17 ([6](#6-choosing-between-commands-m2-i2)).
- **Drawing costs 3 to 5 cycles per pixel** in the 4-bit screen
  ([7](#7-cycles-per-pixel-m2-i2)). The game's busiest frame needs about
  10% of a 60 fps frame at 100 MHz, so the screen layout can stay as it is
  and the GPU needs no speed tricks ([7.1](#71-what-a-frame-of-the-game-costs)).
- **Calyx compiles in under a second; Verilator builds in 4–8 seconds.**
  Simulation speed falls with design size: 3.7 million cycles per second
  for one drawing loop, 0.26 million for sixteen
  ([8](#8-tool-and-simulation-speed-m2-i3)). So the GPU should share one
  drawing loop between commands, and the whole 948-frame play-through
  will take minutes, not seconds.

## 2. Decisions this research starts from

| Decision | Source | Status |
|---|---|---|
| The GPU's logic is written in Calyx, generated with calyx-py | From user ([R2](r2-calyx-filament.md#2-decisions-this-research-starts-from)) | Decided |
| The command FIFO, VRAM and display buffer are our own small SystemVerilog modules | From user (M2 check-in) | Decided |
| Plain Calyx loops first; a Filament pipeline only if measurements need it | From user ([R2](r2-calyx-filament.md#10-open-questions)) | Decided |
| Command encoding and drawing rules as built in M1 | From user ([gpu-api.md](../gpu-api.md#command-encoding-first-version-subset)) | Decided |
| Research before design, written up as R6 | From user (M2 check-in) | Decided |

## 3. Tools and how the experiments run

| Tool | Version |
|---|---|
| Calyx compiler and calyx-py | submodule `third_party/calyx` at `e1bca4b` |
| Verilator | 5.032 |

Every experiment has the same shape, shown below. A design is written in
Python with calyx-py and compiled by Calyx to SystemVerilog. A small
SystemVerilog top module (`top.sv`) joins it to our FIFO and RAM. Verilator
turns the whole thing into a C++ program, and a C++ test bench drives it:
it pushes words into the FIFO, counts clock cycles, and at the end checks
every byte of VRAM against the same operation done in C.

![The test bench pushes words into pf8_fifo; the Calyx design pops them and reads and writes pf8_ram; at the end the test bench compares VRAM with C](img/r6-test-setup.svg)

The experiments are in the repo, in
[`hw/experiments/r6/`](../../hw/experiments/r6/). One script rebuilds and
runs them all: `hw/experiments/r6/run.sh` (output in `build-r6/`).

Two Calyx details matter for reading the experiments:

- A **group** is a set of wire assignments that is active for a while;
  Calyx's control program decides which groups run and in what order. A
  **dynamic** group says when it is finished through its `done` signal; a
  **static** group (`static_group(name, n)`) always takes exactly `n`
  cycles, which lets Calyx schedule it without waiting.
- Calyx switches a group off in the cycle its `done` signal is high. So an
  action inside a group, such as popping the FIFO, happens in every cycle
  the group is active and not done; it does not repeat in the done cycle
  (*measured*, in the generated code: `pop_go = ~pop_done & …`).

## 4. Our two building blocks

*From user:* these are our own SystemVerilog, kept small enough to read in
a minute. Both are in
[`hw/experiments/r6/blocks/`](../../hw/experiments/r6/blocks/).

### 4.1 The FIFO

[`pf8_fifo.sv`](../../hw/experiments/r6/blocks/pf8_fifo.sv), about 35
lines. A FIFO ("first in, first out") is a queue: the CPU pushes command
words in one end, the GPU pops them from the other, in the same order.

- **Storage:** an array of 2^`DEPTH_LOG2` words (512 in the experiments),
  used as a ring. A write pointer says where the next pushed word goes; a
  read pointer says which word is oldest.
- **Full or empty:** each pointer has one extra bit. Equal pointers mean
  empty. Pointers that match except for that top bit mean the writer has
  gone all the way round and caught up with the reader: full.
- **First-word fall-through:** when the FIFO is not empty, the oldest word
  is already on `pop_data`. The reader looks at it, and raises `pop` to
  move on to the next word at the clock edge. This saves a cycle per word
  compared with asking for a word and waiting for it.
- **One clock:** both ends use the same clock. If the CPU and GPU end up on
  different clocks, the FIFO needs a two-clock version
  ([9](#9-not-yet-answered)).

### 4.2 The RAM

[`pf8_ram.sv`](../../hw/experiments/r6/blocks/pf8_ram.sv), about 25 lines.
One port, 8 bits wide, 64 KB in the experiments. It has exactly the ports
and timing of Calyx's own `seq_mem_d1`, so Calyx code drives it as if it
were a Calyx memory:

- Raise `content_en` with an address: the RAM reads that byte, or writes
  `write_data` to it if `write_en` is also high.
- One cycle later, `done` is high, and for a read `read_data` holds the
  byte. `read_data` keeps its value until the next access.

The FPGA tools turn an array written this way into block RAM, the FPGA's
built-in memory. The display buffer will be the same idea with a second
port on the video clock ([9](#9-not-yet-answered)).

## 5. Reading commands from the FIFO (M2-I1)

The FIFO is outside Calyx, so the Calyx design (`main`) sees it as three
ports: `cmd_valid` (the FIFO is not empty), `cmd_data` (the oldest word)
and `cmd_pop` (take it). Experiment 1 pops 1 000 words and adds them up.
The test bench pushes them either every cycle or with gaps, so the design
must sometimes wait ([A.1](#a1-experiment-1-popping-words)).

The pop is one dynamic group, the heart of the connection:

```python
with m.group("pop") as pop:
    word.in_ = this.cmd_data        # the oldest word goes into a register...
    word.write_en = this.cmd_valid  # ...but only once the FIFO has one
    this.cmd_pop = this.cmd_valid   # and it is popped in the same cycle
    pop.done = word.done            # finished one cycle after the write
```

While the FIFO is empty, `cmd_valid` is low: nothing is written, `done`
never comes, and the group simply waits. The cycle a word appears, it is
copied and popped together.

Results (*measured*):

| Variant | Cycles per word | All words popped once, sum right? |
|---|---|---|
| 1: pop into a register, then add in a second group | 6.00 | yes, with and without gaps |
| 2: one group pops, adds and counts | 4.00 | yes, with and without gaps |

The game sends about 180 command words per frame
([7.1](#71-what-a-frame-of-the-game-costs)), so even 6 cycles per word is
about 1 000 cycles a frame: under 0.1% of the frame. Reading commands will
not limit the GPU.

## 6. Choosing between commands (M2-I2)

After reading a header word, the GPU must run the handler for its opcode.
Calyx has no `switch`, so experiment 2 tried three ways to choose among 16
handlers ([A.2](#a2-experiment-2-choosing-between-commands)):

- **chain:** `if op == 0 … else if op == 1 …`, each test in its own
  *condition group* (`comb_group`), the usual way Calyx code is written.
- **chainwire:** the same chain, but each test (`op == k`) is a wire that
  is always computed (a *continuous* assignment), not a condition group.
- **tree:** four levels of `if` on the bits of the opcode, also plain
  wires.

Each was tried with fixed-time (static) and variable-time (dynamic)
handlers. Results, including the pop (*measured*):

| Form | Cycles per command | Same for every opcode? |
|---|---|---|
| chain, condition groups | 21 | yes |
| chainwire | 6 | yes |
| tree | 6 | yes |

With plain wires, choosing costs about 2 cycles on top of the 4-cycle pop,
whichever opcode arrives. With condition groups the chain cost 21 cycles
even for opcode 0, which matches at the first test: Calyx gave each of the
15 tests a cycle of its own, whether or not it was reached. *From
Claude:* the GPU's decoder uses tests on wires; a chain reads more
plainly than a tree at the same cost.

## 7. Cycles per pixel (M2-I2)

Experiment 3 measured three drawing loops, each over a rectangle, against
our RAM ([A.3](#a3-experiment-3-drawing-loops)):

- **fill8:** fill with one byte per pixel; one write per pixel.
- **fill4:** fill in the 4-bit screen layout the GPU uses
  ([architecture](../architecture.md#video-memory-vram)), where two pixels
  share a byte. Each pixel needs a read, a merge of the new half-byte with
  the old one, and a write.
- **spr4:** copy 4-bit sprite pixels into the 4-bit screen, skipping
  colour 0 (transparent): read the sprite byte, read the screen byte,
  write.

Each memory access is a one-cycle static group, chained with
`static_seq`; the loop over a row adds one cycle per pixel and a few per
row (*measured*):

| Loop | Memory accesses per pixel | 64 × 64 | 8 × 8 |
|---|---|---|---|
| fill8 | 1 | 2.14 cycles/pixel | 3.19 |
| fill4 | 2 | 3.14 | 4.19 |
| spr4 | 3 | 4.14 | 5.19 |

So each memory access costs one cycle, plus one per pixel for the loop.
Small shapes pay a little more for starting each row.

### 7.1 What a frame of the game costs

The game's recorded play-through, read with `pf8trace`, averages per frame:
1 `CLS`, 1 `MAP` (16 384 pixels), 24 `SPR`, 18 `GLYPH`, 40 `PAL`, 180
command words, and 18 983 pixels visited in all (23 124 in the busiest
frame). Applying the costs above (*from Claude, estimate*):

| Work | Cycles per frame (average) | How |
|---|---|---|
| `CLS` | 17 500 | 8 192 bytes at fill8's 2.14 |
| `MAP` | 85 000 | 16 384 pixels at spr4's 8 × 8 rate, 5.19 |
| `SPR`, text and rectangles | 13 500 | 2 600 pixels at 5.19 (35 000 in the busiest frame) |
| `FLIP` | about 20 000 | 8 192 bytes copied to the display buffer; not measured |
| Reading and choosing commands | about 1 000 | 180 words |
| **Total** | **about 137 000** | busiest frame about 159 000 |

![Estimated cycles per frame: about 137 000 of the 1 667 000 in a 60 fps frame at 100 MHz, mostly the map](img/r6-frame-budget.svg)

A 60 fps frame at an assumed 100 MHz is 1 667 000 cycles, so the GPU is
busy for about 8% of the frame, 10% at worst. At 50 MHz it would be
16–19%. That leaves a lot of room: the 4-bit screen layout can stay, and
no pipeline or second memory port is needed for this game.

## 8. Tool and simulation speed (M2-I3)

Experiment 4 built designs of growing size: a FIFO reader and decoder
plus 1, 4 or 16 copies of the spr4 loop, one per opcode, all sharing the
RAM. Each ran 2 000 random 8 × 8 sprite commands
([A.4](#a4-experiment-4-design-size)). The real GPU will have roughly 5
to 8 drawing loops' worth of logic if each command keeps its own loop
(*from Claude, estimate*).

| Drawing loops | SystemVerilog lines | calyx-py + Calyx | Verilator build | Simulation speed |
|---|---|---|---|---|
| 1 | 3 309 | 0.1 s | 4 s | 3.66 M cycles/s |
| 4 | 8 007 | 0.2 s | 4 s | 1.12 M cycles/s |
| 16 | 27 195 | 0.6 s | 8 s | 0.26 M cycles/s |

(*Measured* on linux-dev, 16 cores; every run's VRAM matched C.)

Compiling is quick. Simulation speed falls about in proportion to the
design's size, because Verilator works through all of the design's logic
every cycle, including handlers that are idle. Two things did not help:

- Verilator's multi-threading (`--threads 4` and `8`) made it 3 times
  *slower*: the design is too small to split usefully.
- Its faster handling of unknown values (`--x-assign fast`,
  `--x-initial fast`) changed nothing.

One setting mattered a lot: making every signal readable from C++
(`--public-flat-rw`) made simulation 6 to 8 times slower. The test bench
now reads only the RAM's array, marked in the source.

**The whole play-through:** 948 frames at about 140 000 cycles each is
about 130 million cycles. At 1–3.7 million cycles per second that is 35
seconds to 2 minutes; at 0.26 million it would be over 8 minutes.

## 9. Not yet answered

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| M2-I4 | Build an experiment's Calyx output and our blocks for the KV260's FPGA with Vivado: clock speed and size ([R2-I1](r2-calyx-filament.md#9-not-yet-answered), [R2-I2](r2-calyx-filament.md#9-not-yet-answered)) | Confirms the 100 MHz assumption in [7.1](#71-what-a-frame-of-the-game-costs), and that our blocks become block RAM | Once Vivado is installed |
| R6-I1 | The cost of `FLIP`: copying 8 KB of VRAM into the display buffer | The one estimate in [7.1](#71-what-a-frame-of-the-game-costs) not measured | Measured when `FLIP` is built in M2 |
| R6-I2 | Two-clock versions of the FIFO and display buffer | The display buffer is read on the video clock; the FIFO needs two clocks only if the CPU and GPU clocks differ | Display buffer in M4, with scanout; FIFO in M3 if the clocks differ |

## 10. What this means for M2

*From Claude, tentative*, to be written into M2's design:

- **One shared drawing loop.** Instead of a loop per command, the
  commands that draw pixels (`RECT`, `RECTFILL`, `SPR`, `MAP`, `GLYPH`)
  set up a rectangle and a source, and one shared loop visits the pixels.
  It keeps the design small, which keeps simulation fast
  ([8](#8-tool-and-simulation-speed-m2-i3)) and the FPGA design small.
- **Decoder tests as wires**, not condition groups
  ([6](#6-choosing-between-commands-m2-i2)).
- **Keep the 4-bit screen layout** and the one-port VRAM; speed is not a
  problem ([7.1](#71-what-a-frame-of-the-game-costs)).
- **Tests in two sizes:** every build runs a short slice of the
  play-through (for example its first 120 frames, about 5–20 seconds), and
  the whole play-through runs on request.

## 11. Open questions

None. The choices in [10](#10-what-this-means-for-m2) are Claude's
proposals for the M2 design and will be listed there for review.

## Appendix A. Experiment details

All four experiments live in [`hw/experiments/r6/`](../../hw/experiments/r6/),
each with its design (`.py`), top module (`top.sv`) and test bench
(`tb.cpp`); [`run.sh`](../../hw/experiments/r6/run.sh) builds and runs them.

### A.1 Experiment 1: popping words

[`exp1/pop.py`](../../hw/experiments/r6/exp1/pop.py). The test bench
pushes 1 000 pseudo-random words, either every cycle (`gap 0`) or one in
four cycles (`gap 3`), counts pops, and checks the sum. Variant 2's group:

```python
with m.group("pop_add") as pop_add:
    add.left = acc.out
    add.right = this.cmd_data      # add the word straight from the FIFO
    acc.in_ = add.out
    acc.write_en = this.cmd_valid
    i.in_ = inc.out                # count it (inc = i + 1)
    i.write_en = this.cmd_valid
    this.cmd_pop = this.cmd_valid
    pop_add.done = acc.done
```

### A.2 Experiment 2: choosing between commands

[`exp2/dispatch.py`](../../hw/experiments/r6/exp2/dispatch.py). Each
handler adds a different constant to a total, so the test bench can tell
the right one ran. It was run with every header carrying opcode 0, every
header opcode 15, and random opcodes. The `chainwire` tests:

```python
for k in range(15):
    e = m.eq(4, f"is{k}")
    with m.continuous:              # computed all the time, not in a group
        e.left = op.out
        e.right = cb.const(4, k)
    tests.append(e)
body = arms[15]
for k in range(14, -1, -1):
    body = cb.if_(tests[k].out, arms[k], body)
```

### A.3 Experiment 3: drawing loops

[`exp3/pixels.py`](../../hw/experiments/r6/exp3/pixels.py). VRAM starts
full of random bytes. Each loop ran over a 64 × 64 rectangle at (0, 0) and
an 8 × 8 one at (3, 5); the odd position tests pixels that start in the
upper half of a byte. The fill4 pixel is two one-cycle steps:

```python
with m.static_group("rd", 1):       # cycle 1: read the screen byte
    vram.addr0 = screen_addr()
    vram.content_en = cb.HI
with m.static_group("wr", 1):       # cycle 2: write it back, merged
    vram.addr0 = screen_addr()
    o = merged(this.col)            # o = x is odd
    vram.write_data = o @ merge_hi.out   # odd x: new colour in the top half
    vram.write_data = ~o @ merge_lo.out  # even x: in the bottom half
    vram.write_en = cb.HI
    vram.content_en = cb.HI
    advance_x()
inner = cb.static_seq(m.get_group("rd"), m.get_group("wr"))
```

### A.4 Experiment 4: design size

[`exp4/scale.py`](../../hw/experiments/r6/exp4/scale.py) reuses
experiment 3's spr4 loop as a Calyx component (`draw_component`) and
makes 1, 4 or 16 copies. Each copy receives the shared VRAM as a `ref`
cell when it is called (`invoke`), so all copies draw into one RAM. A
header word carries the copy to use, the square's size and its position;
the test bench sends 2 000 random 8 × 8 commands.
