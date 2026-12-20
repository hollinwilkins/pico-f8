# The pico-f8 console on the board: a guide for newcomers

Status: covers all of milestone 5. The game runs on the CV32E40P in the
KV260's FPGA, draws with the GPU there, and shows on HDMI at 60 fps. It
is playable with the KVM's keyboard; how long a key takes to reach the
screen is measured in 5.3, and a long run is in 7.3.
The design and its reasons are in [milestone5.md](planning/milestone5.md).
This guide explains how it works.

Contents

- [1. How to read this guide](#1-how-to-read-this-guide)
- [2. Playing the game on the board](#2-playing-the-game-on-the-board)
- [3. What changed in the board design](#3-what-changed-in-the-board-design)
  - [3.1 The console without its GPU](#31-the-console-without-its-gpu)
  - [3.2 Who feeds the GPU](#32-who-feeds-the-gpu)
  - [3.3 The new registers](#33-the-new-registers)
  - [3.4 Resets, and a falling edge for the CPU](#34-resets-and-a-falling-edge-for-the-cpu)
- [4. Frame ticks on the board](#4-frame-ticks-on-the-board)
  - [4.1 A tick at each picture](#41-a-tick-at-each-picture)
  - [4.2 One frame, from tick to screen](#42-one-frame-from-tick-to-screen)
  - [4.3 Replay: one frame at a time](#43-replay-one-frame-at-a-time)
- [5. Keys to buttons](#5-keys-to-buttons)
  - [5.1 Reading the keyboard](#51-reading-the-keyboard)
  - [5.2 Presses shorter than a frame](#52-presses-shorter-than-a-frame)
  - [5.3 How long a key takes to reach the screen](#53-how-long-a-key-takes-to-reach-the-screen)
- [6. `pf8-run`, step by step](#6-pf8-run-step-by-step)
- [7. Testing](#7-testing)
  - [7.1 In simulation](#71-in-simulation)
  - [7.2 Breaking it on purpose](#72-breaking-it-on-purpose)
  - [7.3 On the board](#73-on-the-board)
- [8. Size and timing](#8-size-and-timing)
- [9. Two bugs found on the board](#9-two-bugs-found-on-the-board)
- [Appendix A. Glossary](#appendix-a-glossary)
- [Appendix B. Files](#appendix-b-files)

## 1. How to read this guide

This guide follows on from the [console guide](console-hardware.md) (the
CPU, its RAMs, its registers and frame ticks, all in simulation) and the
[video guide](video-hardware.md) (the board design, the ARM side's
programs, and HDMI). It assumes both. Section 2 is all you need to play.
Sections 3 to 6 explain what milestone 5 added; 7 to 9 how it was tested
and what went wrong on the way.

Labels: *measured* means a number from a run; *from user* a decision you
made; anything unlabelled describes the design as built.

## 2. Playing the game on the board

From any computer on the same network as the KVM:

1. Open the KVM's web page in a browser. It shows the board's HDMI output
   (Linux's console, normally) and sends your keyboard to the board as a
   USB keyboard.
2. Start the game, either on the board's console in that page (log in,
   then type the command), or over ssh:
   ```
   sudo pf8-run /usr/local/share/pf8/hedgehog.pf8
   ```
   The design must be loaded first; after the board restarts, that is
   `sudo xmutil loadapp pf8`.
3. Play in the KVM's page: arrows move; X or Z starts. Esc ends the
   game, and the screen goes back to Linux's console.

*From user* (M5-Q1): a game is started by hand like this; nothing starts
it at boot. If it was started over ssh, Ctrl-C there also ends it.

`pf8-run` prints a line when the cart is loaded (in about 5 ms), any debug
text the game writes, and at the end how many frames ran.

## 3. What changed in the board design

![The board registers load the CPU and pass keys to it; the CPU's commands or pf8-play's words go through the GPU input switch to the GPU, the display buffer and scanout; the display buffer sends a tick to the CPU at each video frame](planning/img/m5-board-blocks.svg)

Milestone 4's board design had one source of GPU commands: the ARM side,
writing words to a register. Milestone 5 adds the console from milestone
3, the CPU with its program RAM, cart buffer, bus and registers, next to
the GPU it already had.

### 3.1 The console without its GPU

Milestone 3 built the console as one block with M2's GPU inside, on one
clock. The board's GPU is different: its display buffer has two banks
that scanout reads on the pixel clock ([video guide,
6.4](video-hardware.md#64-taking-the-gpu-out-of-its-buffer)). So the
console was split in two:

- [`pf8_console_core.sv`](../hw/console/rtl/pf8_console_core.sv): the CPU,
  the RAMs, the bus and the registers, with the GPU's ports (command words
  out; full, read-back words, idle and flips in) on the outside.
- [`pf8_console.sv`](../hw/console/rtl/pf8_console.sv): the core plus M2's
  single-clock GPU, exactly the block milestone 3 had. Its bench and FPGA
  check use it, and all 12 console tests pass unchanged.

The board connects the core to its own GPU.

### 3.2 Who feeds the GPU

A switch in front of the GPU, `CONTROL` bit 2, picks the CPU (1) or the
ARM side's `GPU_CMD` register (0). The side not picked sees a full command
queue and an empty read-back queue:

- the ARM side's words are dropped and counted, as M4 already did when
  the queue was full, and `GPU_FREE` reads 0;
- the CPU simply waits, as it does whenever the queue is full.

Keeping the ARM side's path costs a few LUTs and keeps M4's tools
working: `pf8-play` still plays a recorded trace at 60 fps with the CPU
held.

### 3.3 The new registers

After M4's, at offsets from `0xA000_0000`
([`pf8_board_regs.sv`](../hw/board/rtl/pf8_board_regs.sv)):

| Offset | Name | Access | Meaning |
|---|---|---|---|
| `0x08` | `CONTROL` | read/write | M4's bit 0 (video on) and bit 1 (hold in reset: now the console too), plus bit 2: the CPU feeds the GPU; bit 3: the CPU runs; bit 4: replay mode |
| `0x30` | `LOAD_ADDR` | read/write | Word address of the next load; bit 15 picks the cart buffer |
| `0x34` | `LOAD_DATA` | write | Writes a word at `LOAD_ADDR`, then adds one to it. Only while the CPU is held |
| `0x38` | `SEED` | read/write | The game's random seed |
| `0x3C` | `BOOT_ADDR` | read/write | Where the CPU starts |
| `0x40` | `BUTTONS` | read/write | Buttons held: player 0 in bits 7–0 |
| `0x44` | `FRAME` | read | The console's frame ticks |
| `0x48` | `TICK_LIMIT` | read/write | In replay mode, no tick once `FRAME` reaches it |
| `0x4C` | `TEXT` | read | Takes a character of the game's debug text: bit 8 set if there was one |
| `0x50` | `EXIT` | read | Bit 31 set once the game has exited; its code below |
| `0x54` | `BAD_ACCESS` | read | The console's bad accesses |
| `0x58` | `TEXT_DROPPED` | read | Characters lost because the text queue was full |
| `0x5C` | `PRESSED` | read/write | Presses since the last tick: a write adds bits, each tick clears them ([5.2](#52-presses-shorter-than-a-frame)) |

M4's rule still holds: the ARM side never waits on the bus. It also
holds the other way round: the game never waits for the ARM side. Its
debug text goes into a 512-character queue, and characters that find the
queue full are dropped and counted.

### 3.4 Resets, and a falling edge for the CPU

`CONTROL` bit 1 now resets the console as well as the GPU, so each game
starts from nothing without reloading the FPGA. Bit 3 releases the CPU on
its own, after loading.

One detail comes from research R7: most of CV32E40P's flip-flops reset on
the *falling edge* of their reset. On the FPGA a reset held low works
anyway, but in simulation the reset must actually fall once. The CPU's
reset is "console not held, and CPU running", and the two flip-flops that
make it start at "not held" and "running". At the first clock of the
ARM side's reset both change, so the CPU's reset falls. `pf8-run` does
the same when it starts a game: it holds the console with the CPU still
"running" for one write, then stops the CPU for loading.

## 4. Frame ticks on the board

### 4.1 A tick at each picture

The game runs one frame per **tick** ([console guide](console-hardware.md)).
In milestone 3 a tick came every 1 666 667 cycles of the 100 MHz clock.
On the board it comes from the video instead: the display buffer already
counts finished pictures on the CPU's clock (`VIDEO_FRAMES`), and a tick
is that count moving on. The console's registers gained a third tick
mode for it ([`pf8_mmio.sv`](../hw/console/rtl/pf8_mmio.sv)).

Taking ticks from the video means each game frame starts right after a
picture ends, and the 100 MHz counter can never drift from the screen's
60 Hz.

### 4.2 One frame, from tick to screen

![At tick k the CPU runs game frame k for about 1.5 ms and the GPU draws it and flips; the frame waits in the back bank and is on screen from tick k+1; a key tapped between ticks is held in PRESSED and latched at tick k+1](img/console-board-frame.svg)

At tick k the display buffer swaps, so the frame drawn after tick k−1 goes
on screen. The CPU, waiting in `FRAME_WAIT`, starts game frame k: it reads
the buttons latched at the tick, updates and draws. The GPU draws as the
commands come and ends with a FLIP, which copies the frame into the back
bank. *Measured* on the board: from the tick to the FLIP done takes
1.55 ms on average and 2.30 ms at worst, out of 16.7 ms. The frame waits
in the back bank until the next picture ends, at tick k+1, when it goes on
screen.

So a frame is on screen one tick after its own tick: between 17 and
34 ms after a key press reaches the board, depending on where in the
frame it arrives. The KVM adds much more on top
([5.3](#53-how-long-a-key-takes-to-reach-the-screen)).

### 4.3 Replay: one frame at a time

To check the board against the desktop, `pf8-run --replay` plays M1's
recorded input log. Frame n must see exactly frame n's buttons. Linux
cannot promise to write them within a 16.7 ms window, so replay mode
(`CONTROL` bit 4) takes the timing away from Linux:

1. `pf8-run` waits until `FRAME` is n and the game has drawn frame n
   (`GPU_FLIPS` reaches n).
2. It writes frame n's buttons, then raises `TICK_LIMIT` to n+1.
3. The next picture's end gives tick n+1, and the game runs.

A tick also needs the CPU to be waiting for it. In normal play, a tick
that comes while the game is busy simply passes, and the game skips that
frame, as PICO-8 does. In replay, a lost tick would leave the game
waiting for a tick that `pf8-run` never allows
([9](#9-two-bugs-found-on-the-board)). So in replay mode a tick waits for
the CPU to reach `FRAME_WAIT`.

If `pf8-run` is late, the game waits; it never sees the wrong buttons.
*Measured:* the whole 948-frame log replays at 59.9 frames a second.

## 5. Keys to buttons

### 5.1 Reading the keyboard

Linux shows each keyboard as an **evdev** device: a file in `/dev/input`
that gives one event per key going down or up. `pf8-run` finds the
keyboard in `/dev/input/by-id` (the KVM's is
`usb-Glinet_Glinet_Composite_Device_*-event-kbd`), and **grabs** it while
the game runs, so its keys go only to the game and not to the login
prompt on Linux's console. The keys are the desktop's: arrows; Z, C or N
for O; X, V or M for X.

### 5.2 Presses shorter than a frame

`pf8-run` writes `BUTTONS` whenever a key goes down or up, and the console
latches the buttons at each tick. A key pressed and released between two
ticks would then never be seen. *Measured:* a key sent through the KVM's
own interface does exactly that: down and up 2 ms apart.

So each press is also written to `PRESSED`, which keeps it until the next
tick. The console sees `BUTTONS | PRESSED`; the tick latches that and
clears `PRESSED` in the same cycle (a press written in that very cycle is
kept for the next tick). The hardware does the clearing because only it
knows exactly when the tick was. *Measured:* three 2 ms taps of the up
arrow through the KVM moved the hedgehog up three rows.

### 5.3 How long a key takes to reach the screen

Investigation M5-I4. *Measured* (2026-12-20), in four parts:

| Part | Time | How |
|---|---|---|
| KVM: the key request, to the key's event on the board | 58–89 ms, median 74 (15 keys) | `scripts/kvm-latency.py --arrival`: the key's evdev time stamp against the time the request was sent, the two clocks compared over one open ssh session (to within 2 ms) |
| Board: the key event, to its frame going on screen | 17.1–33.2 ms, mean 25.9 (51 presses) | `pf8-run` follows each press: the tick that latches it, the FLIP after that tick, and `GPU_SHOWN` reaching that FLIP |
| Scanout: the swap, to the hedgehog's row being sent | about 14 ms | Worked out: the picture starts 110 lines (2.4 ms) after the swap, and the bottom sidewalk is 520 lines (11.6 ms) further down |
| Whole path: the key request, to a KVM snapshot showing the move | 157–404 ms, median 252 (12 trials) | `scripts/kvm-latency.py`: sends Left or Right and polls the KVM's snapshots, about 10 a second, until the sidewalk changes |

The board's own part is about 40 ms from key to the hedgehog's row on
screen, within what the design expects (one to two frames, plus
scanout). The KVM's part is most of the rest: about 75 ms to deliver a
key, and roughly 100 ms from HDMI to its snapshot (what is left once the
other parts, and half the 95 ms between snapshots, are taken away). The
KVM's video in a browser has its own buffering, which these numbers do
not include.

With a monitor and a USB keyboard plugged into the board, only the
board's part would remain: about 25 to 45 ms.

## 6. `pf8-run`, step by step

[`ps/pf8_run.c`](../ps/pf8_run.c), on the ARM side:

1. Read the cart and check it (magic, version, size, CRC, sections), with
   the same code as the desktop and the bench
   ([`pf8cart.c`](../sdk/src/pf8cart.c)).
2. Hold everything: `CONTROL` with bit 1 set (and bit 3 for one write, for
   the falling edge in [3.4](#34-resets-and-a-falling-edge-for-the-cpu)).
3. While still held, set `TICK_LIMIT` and `BUTTONS` to 0. They are not
   reset with the console, and the last game left them set
   ([9](#9-two-bugs-found-on-the-board)).
4. Release the console, with the CPU held. Write all 128 KB of program
   RAM (the cart's code, zeros elsewhere) and the whole cart into the
   cart buffer through `LOAD_DATA`, then `SEED` and `BOOT_ADDR`. *Measured:*
   about 5 ms for the game's 20 KB cart. `LOAD_ADDR` is read back to check that
   every write arrived.
5. Switch the screen to live video, as `pf8-video live` does, grab the
   keyboard, and set bit 3: the CPU starts.
6. Until the game ends: pass keys ([5](#5-keys-to-buttons)), or the log in
   replay; print debug text from `TEXT`; watch `EXIT`; and every half
   second check that Linux's display driver has not taken the screen back
   (switching again if it has, as `pf8-video watch` does).
7. On Esc, Ctrl-C or the game's exit: hold the CPU, let go of the
   keyboard, print the frames run (and, after play, how long key presses
   took to reach the screen), and put Linux's console back
   (`pf8-video restore`).

Options: `--replay log` plays a recording; `--stop n` stops it once frame
n is on screen (and prints which of the desktop's frames that is);
`--hold s` waits before restoring; `--stay` leaves the last frame up;
`--seed n` and `--keyboard dev` override the defaults.

## 7. Testing

### 7.1 In simulation

The board bench ([`board_tb.cpp`](../hw/board/tb/board_tb.cpp)) drives the
whole board core over AXI4-Lite, both clocks running, as in M4. Two new
sections drive it the way `pf8-run` does:

- **Section 6, the console's text and exit.** A small program
  ([`text.c`](../hw/board/tests/text.c)) writes a line and 600 more
  characters, then exits with a code made of the seed and whether `FRAME`
  was 0. It is loaded in replay mode with `TICK_LIMIT` 0. The bench reads
  nothing until it has exited, then expects exactly the first 512
  characters through `TEXT`, 109 in `TEXT_DROPPED`, the right `EXIT`, and
  `FRAME` still 0. It also checks that the ARM side's `GPU_CMD` is shut
  while the CPU feeds the GPU, that holding the console clears `EXIT` and
  the queue, and that `PRESSED` gathers presses until a tick clears it.
- **Section 7, the game's cart, replayed.** The cart is loaded and M1's
  input log replayed for 46 frames, as `pf8-run --replay` does. The first
  button press is at frame 40. Even frames' buttons go in through
  `PRESSED`, odd frames' through `BUTTONS`. The CPU is started 50 000
  cycles before a picture ends: the game takes about 175 000 to start, so
  the first tick comes while it is busy. Every 9th frame, and the last,
  the picture captured from the video output is hashed and must equal the
  desktop's hash for that frame (M1's `hedgehog.hashes`). Every frame of
  the recording differs from the one before, so an off-by-one fails.

The test `board_console` runs both, in about 4½ minutes. *Measured:* all
59 tests pass.

### 7.2 Breaking it on purpose

As in milestones 3 and 4, each new check was shown to catch a real bug.
Thirteen bugs were put in by hand, one at a time, and the bench rebuilt.
Every one failed a test:

| Bug | Caught by |
|---|---|
| `LOAD_ADDR` never moves on | section 6: the program never exits |
| `LOAD_ADDR` bit 15 ignored (no cart loaded) | section 7: frame 0 never drawn |
| Ticks not held by `TICK_LIMIT` | section 7: `FRAME` past the limit |
| No video tick | section 7: no tick |
| In replay, a tick does not wait for the CPU | section 7: frame 0 never drawn |
| Text drops not counted | section 6 |
| `EXIT` not cleared by holding | section 6 |
| The ARM side's words not refused while the CPU feeds the GPU | section 6 |
| Reading `TEXT` does not take the character | section 6 |
| `SEED` not passed to the console | section 6 |
| `PRESSED` never cleared | section 6 |
| `PRESSED` not given to the console | section 7: frame 45's picture |
| Buttons never reach the console | section 7: frame 45's picture |

### 7.3 On the board

*Measured* (2026-12-20):

- `pf8-run --replay` stopped at frames 1, 60, 120, 500 and 948: each
  picture, captured through the KVM, matches the desktop's frame with
  `scripts/kvm-frame.py` (the check and its limits are in the [video
  guide, 10](video-hardware.md#10-checking-frames-on-hdmi)).
- The whole log replays at 59.9 frames a second; each frame takes 1.55 ms
  on average from its tick to its FLIP done, 2.30 ms at worst.
- Replayed to frame 120 twelve times in a row: all identical, all at 60
  frames a second.
- Played with keys sent through the KVM: X starts the game, three taps of
  the up arrow move the hedgehog three rows, Esc ends it and Linux's
  console comes back with none of the keys typed into it.
- M4's `pf8-play` still plays the whole trace at 60.00 fps with no late
  frames on the new design.
- A long run, `scripts/board-soak.sh --console 1.85`: the whole log
  replayed 364 times in 1 h 51 min, each at 59.93 to 59.99 frames a
  second with no frame over 16 ms, and each last frame matching on HDMI.
  The serial console was recorded throughout, with the kernel's console
  messages turned up (`dmesg -n 8`): nothing. M4's one unexplained freeze
  ([video guide, 11](video-hardware.md#11-the-whole-game-at-60-fps)) did
  not happen again in the board's 3 ½ hours up.

## 8. Size and timing

*Measured* (Vivado 2026.2, the whole board design for the KV260):

| | Used | Of the chip |
|---|---|---|
| LUTs | 15 457 | 13.2% |
| Flip-flops | 6 675 | 2.9% |
| Block RAM tiles | 20 (the GPU's and the display buffer's) | 13.9% |
| UltraRAM blocks | 16 (program RAM and the cart buffer) | 25% |
| DSPs | 7 (the CPU's multiplier and FPU) | 0.6% |

The console core is 11 170 of those LUTs, most of them the FPU.

Timing is met at 100 MHz: M5-I3 is answered without the 50 MHz fallback.
The margin is small and moves from build to build: +0.348 ns in the first
build, +0.082 ns in the last, against M3's +0.432 ns for the console
alone. The slowest path is the one M3 found, between two pipeline stages
inside the FPU's multiply-add. If a later change makes it fail, the
fallback from M3-Q5 (*from user*: the whole design on one 50 MHz clock)
still stands.

## 9. Two bugs found on the board

The simulation passed before the design reached the board. Two bugs
showed up only there, because on the board one game follows another and
the timing between the ARM side and the video varies.

**A stale tick limit.** The third replay in a row hung at frame 1.
`TICK_LIMIT` keeps its value from the last game: the registers reset only
with the ARM side, not with the console. `pf8-run` released the console
and only then set `TICK_LIMIT` to 0. If a picture ended in that short gap,
the old limit let a tick through, `FRAME` became 1 before the replay
started, and the replay waited for ever for a 0. The fix: set
`TICK_LIMIT` and `BUTTONS` while the console is still held. `pf8-run` now
also refuses to start a replay if `FRAME` is not 0.

**A lost first tick.** About one replay in six then ran a frame short
(and hung at frame 1, once `pf8-run` waited for each frame to be drawn). The game takes about 1.75 ms to start before its
first `FRAME_WAIT`. If a picture ended in that time, the first tick came
while the game was busy and was lost (`FRAME` moved on; the game did not).
In normal play that costs one frame at the start. In replay it meant the
game waited for a tick that `pf8-run` would not allow until the game had
drawn. The fix is in the hardware: in replay mode a tick waits for the
CPU ([4.3](#43-replay-one-frame-at-a-time)). The bench now starts the game
just before a picture ends, so the first tick always comes during
start-up. Without the fix it fails; with it, it passes, and twelve
replays on the board in a row ran clean.

## Appendix A. Glossary

- **Cart** (`.pf8`): the game as one file: its code, sprites, map and
  more, with a checksum ([milestone 3,
  4.7](planning/milestone3.md#47-the-cart-format)).
- **evdev**: Linux's interface to input devices: one file per device, one
  event per key down or up.
- **Grab** (`EVIOCGRAB`): taking an evdev device for one program, so its
  events go nowhere else.
- **Replay mode**: `CONTROL` bit 4. Ticks stop at `TICK_LIMIT` and wait
  for the CPU, so the ARM side can feed a recording one frame at a time.
- **Tick**: the start of a game frame. On the board, the end of each
  video picture.
- **UltraRAM**: the chip's large RAM blocks (32 KB each); the console's
  two 128 KB RAMs use 16 of the 64.

## Appendix B. Files

| File | What |
|---|---|
| [`hw/console/rtl/pf8_console_core.sv`](../hw/console/rtl/pf8_console_core.sv) | The console without its GPU |
| [`hw/console/rtl/pf8_console.sv`](../hw/console/rtl/pf8_console.sv) | The core plus M2's GPU, as M3 had it |
| [`hw/console/rtl/pf8_mmio.sv`](../hw/console/rtl/pf8_mmio.sv) | The console's registers: the video tick, the tick limit and waiting |
| [`hw/board/rtl/pf8_board_core.sv`](../hw/board/rtl/pf8_board_core.sv) | The board design: the console, the GPU switch, the text queue, `PRESSED` |
| [`hw/board/rtl/pf8_board_regs.sv`](../hw/board/rtl/pf8_board_regs.sv) | The ARM side's registers |
| [`hw/board/fpga/build.tcl`](../hw/board/fpga/build.tcl) | The Vivado build, now with CV32E40P and the UltraRAM body |
| [`hw/board/tb/board_tb.cpp`](../hw/board/tb/board_tb.cpp) | The board bench, sections 6 and 7 new |
| [`hw/board/tests/text.c`](../hw/board/tests/text.c) | The test program for section 6 |
| [`ps/pf8_run.c`](../ps/pf8_run.c) | `pf8-run`, the console daemon |
| [`ps/pf8_board.h`](../ps/pf8_board.h) | The registers, for the ARM side's programs |
| [`hw/board/build.sh`](../hw/board/build.sh) | Builds and installs it all, now with the cart and the log |
| [`scripts/kvm-latency.py`](../scripts/kvm-latency.py) | Times a key through the KVM: to the board, and to the KVM's picture |
| [`scripts/board-soak.sh`](../scripts/board-soak.sh) | Long runs; `--console` replays through `pf8-run` |
