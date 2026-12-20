# Milestone 5: the game on the board

Status: done (2026-12-20). The game runs on the board's CPU and is
playable through the KVM. Designed and agreed at the check-in
(2026-12-20), then built in four phases. The guide is [console-on-board.md](../console-on-board.md).
Everything below is *from Claude, tentative* unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases](#3-phases)
  - [3.1 P1: the console in the board design](#31-p1-the-console-in-the-board-design)
  - [3.2 P2: the console daemon](#32-p2-the-console-daemon)
  - [3.3 P3: the keyboard](#33-p3-the-keyboard)
  - [3.4 P4: playing through the KVM](#34-p4-playing-through-the-kvm)
- [4. Design](#4-design)
  - [4.1 What changes in the board design](#41-what-changes-in-the-board-design)
  - [4.2 The frame tick from the video](#42-the-frame-tick-from-the-video)
  - [4.3 New registers](#43-new-registers)
  - [4.4 Loading and starting a cart](#44-loading-and-starting-a-cart)
  - [4.5 Keys and buttons](#45-keys-and-buttons)
  - [4.6 Replaying a recorded game](#46-replaying-a-recorded-game)
  - [4.7 Testing](#47-testing)
  - [4.8 Files and build](#48-files-and-build)
- [5. Investigations](#5-investigations)
- [6. Open questions](#6-open-questions)

## 1. Goal

*From user:* run the game on the board: the RISC-V processor in the PL,
the console daemon on the PS, keyboard input. *From user* (2026-12-20):
play it through the KVM, from a browser on another computer, to see the
real hardware running.

Done when:

1. The game, as a `.pf8` cart, runs on the CV32E40P in the PL, draws with
   the GPU in the PL, and shows on HDMI at 60 fps.
2. It is playable with the KVM's keyboard, from the KVM's web page.
3. M1's recorded play-through, replayed on the board, gives the same
   frames as the desktop, checked through the KVM
   ([4.6](#46-replaying-a-recorded-game)).
4. The guide gains a part on the console on the board.

![The console daemon loads the cart and passes keyboard input to the CPU subsystem over AXI; the GPU and scanout send live video to HDMI](img/m5-game-board.svg)

## 2. Decisions this milestone starts from

- *From user:* keyboard only, read on the PS; the KVM's keyboard counts.
- *From architecture draft:* the PS console daemon loads the PL design and
  the cart, releases the processor from reset, and forwards input.
- *From user*, at M3's check-in (M3-Q5): if the console misses 100 MHz,
  run it all on one 50 MHz clock instead.
- *From M3:* the console (`pf8_console.sv`) has a loader port for
  whatever loads the game, takes its buttons as 16 wires latched at each
  frame tick, and was planned to take its tick from the video once there
  was video ([milestone 3, 4.6](milestone3.md#46-frame-timing-and-buttons)).
  Built alone, out of context, it met 100 MHz with 0.432 ns to spare
  ([milestone 3, P6](milestone3.md#36-p6-fpga-build-check)).
- *From M4:* the board design (registers, GPU, display buffer, scanout)
  and its tools: `pf8-video` to switch the screen, `pf8-play` to play a
  recorded trace ([video-hardware.md, 8–9](../video-hardware.md#8-the-board-design)).
- *From user* (2026-12-20): automatic updates are off on the board; it
  stays on kernel 6.8.0-1036.
- *From user*, at the check-in (2026-12-20):
  - M5-Q1: a game is started by hand, `sudo pf8-run` with the cart, over
    ssh or typed into the board's console through the KVM. No service at
    boot. When it ends, HDMI shows Linux's console again
    ([4.4](#44-loading-and-starting-a-cart)).
  - M5-Q2: Esc ends the game, as it closes the desktop window
    ([4.5](#45-keys-and-buttons)).
  - M5-Q3: the guide is a new file, `docs/console-on-board.md`.
- *Measured* (2026-12-20), on the board:
  - The KVM's keyboard is a USB keyboard to the board, at
    `/dev/input/by-id/usb-Glinet_Glinet_Composite_Device_*-event-kbd`.
  - A key sent through the KVM's own interface arrives as a press and a
    release 2 ms apart, much shorter than a 16.7 ms frame. Sampling the
    keys once a frame would miss it ([4.5](#45-keys-and-buttons)).

## 3. Phases

In order. Each phase ends with its tests passing, a section of the guide
written, and a check-in.

| Phase | Status | Where |
|---|---|---|
| P1 the console in the board design | Done: 59 tests pass; 13 bugs put in by hand all caught; 100 MHz met (M5-I3) | `hw/console/`, `hw/board/` |
| P2 the console daemon | Done: replayed frames 1, 60, 120, 500 and 948 match the desktop's on HDMI; 948 frames at 59.9 a second; two bugs found on the board and fixed | `ps/` |
| P3 the keyboard | Done: playable with the KVM's keys; 2 ms taps count | `ps/`, `hw/board/` |
| P4 playing through the KVM | Done: M5-I4 answered (the KVM is most of the delay); a 1 h 51 min run of 364 replays, all clean; M5-I2 still needs a person at the board | `ps/`, `scripts/`, `docs/` |

### 3.1 P1: the console in the board design

- Take the GPU out of `pf8_console`: the console becomes the CPU, its
  RAMs, the bus and the registers, with the GPU's ports outside. M3's
  bench wraps it with `pf8_gpu_single` as before
  ([4.1](#41-what-changes-in-the-board-design)).
- A third frame-tick mode: a tick at each new video frame
  ([4.2](#42-the-frame-tick-from-the-video)).
- The board core gains the console, the switch in front of the GPU, and
  the new registers ([4.3](#43-new-registers)).
- The board bench loads the game cart through the registers, as the
  daemon will, replays M1's input log and checks the frames
  ([4.7](#47-testing)).
- Build for the board at 100 MHz; if it misses, the 50 MHz fallback.
  Answers [M5-I3](#5-investigations).
- Guide: the console in the board design.

Done. *Measured:* all 59 tests pass (`board_console` is new, about 4½
minutes); the 12 console tests pass unchanged with the GPU taken out of
the console. Thirteen bugs put in by hand were all caught
([guide, 7.2](../console-on-board.md#72-breaking-it-on-purpose)). The
board design meets 100 MHz: +0.348 ns in the first build, +0.082 ns in
the last; 15 457 LUTs, 20 block RAMs, 16 UltraRAMs
([guide, 8](../console-on-board.md#8-size-and-timing)). As built,
different from the design below:

- The console core is a new file, `pf8_console_core.sv`, and
  `pf8_console.sv` keeps M3's name and ports by wrapping it with
  `pf8_gpu_single`. M3's bench and FPGA check use it unchanged.
- `CONTROL` bit 1 holds the console in reset as well as the GPU.
- A `TEXT_DROPPED` register (`0x58`) counts lost debug text, and a
  `PRESSED` register (`0x5C`) was added in P3 ([4.5](#45-keys-and-buttons)).
- In replay mode a tick also waits for the CPU to be in `FRAME_WAIT`,
  added after P2 found a lost first tick on the board
  ([4.6](#46-replaying-a-recorded-game)).
- The bench replays 46 frames (the first button press is at frame 40)
  and checks every 9th picture's hash against M1's.

### 3.2 P2: the console daemon

- `pf8-run`: check the cart, load it, release the CPU, switch the screen
  to the game, print the game's debug text, and put the console back when
  the game exits or the program is stopped
  ([4.4](#44-loading-and-starting-a-cart)).
- `--replay`: M1's input log, a frame at a time
  ([4.6](#46-replaying-a-recorded-game)); frames checked through the KVM
  with `scripts/kvm-frame.py`.
- Guide: the daemon.

Done. *Measured* on the board: `--replay --stop` at frames 1, 60, 120, 500
and 948, each picture matching the desktop's frame through the KVM; the
whole log at 59.9 frames a second, each frame 1.55 ms on average from
tick to FLIP done (2.30 ms worst); loading takes about 5 ms. Two bugs
appeared only on the board, both now fixed and tested
([guide, 9](../console-on-board.md#9-two-bugs-found-on-the-board)): a
tick limit left over from the last game let a tick through before a
replay started, and a tick during the game's start-up was lost.
`pf8-run` now waits for each frame to be drawn before allowing the next
tick in replay, and reports how long frames took.

### 3.3 P3: the keyboard

- Read the keyboard with evdev; take it for the game while it runs, so
  the keys do not also type into Linux's console; turn keys into buttons
  so that a press shorter than a frame still counts
  ([4.5](#45-keys-and-buttons)).
- Esc (and Ctrl-C) ends the game, as on the desktop.
- Guide: keys to buttons.

Done. *Measured:* through the KVM, X starts the game, three 2 ms taps of
the up arrow move the hedgehog three rows, and Esc ends the game and
gives the screen back to Linux's console, with none of the keys typed
into it. The "pressed since the last tick" set is kept by the hardware
(`PRESSED`, cleared at each tick) rather than by `pf8-run`: only the
hardware knows exactly when the tick was.

### 3.4 P4: playing through the KVM

- Play from the KVM's web page; measure how long a key takes to reach the
  screen ([M5-I4](#5-investigations)).
- Long runs with the serial console recorded
  ([M5-I1](#5-investigations)).
- Guide: setting it up and playing; README.

Done. *Measured:* M5-I4 as in [section 5](#5-investigations): `pf8-run`
now follows each key press to its frame on screen and reports the times,
and `scripts/kvm-latency.py` times the KVM's part. A run of
`scripts/board-soak.sh --console` (new: replays the whole log through
`pf8-run` and checks the last frame on HDMI) lasted 1 h 51 min: 364
plays, each at 59.93 to 59.99 frames a second with no frame over 16 ms,
each last frame matching, and nothing on the serial console. The guide's
section 2 is how to play; the README says the same in short.

## 4. Design

### 4.1 What changes in the board design

![The board registers load the CPU and pass keys to it; the CPU's commands or pf8-play's words go through the GPU input switch to the GPU, the display buffer and scanout; the display buffer sends a tick to the CPU at each video frame](img/m5-board-blocks.svg)

M4's board design had one source of GPU commands: the PS, writing words
to a register. M5 adds the console from M3, and a switch in front of the
GPU picks which one feeds it:

| Block | Change |
|---|---|
| `pf8_console.sv` | Loses its GPU: its GPU ports (command, read-back, idle, flips) come out to the board. M3's tests wrap it with `pf8_gpu_single` and run unchanged |
| `pf8_mmio.sv` | A third frame-tick mode, from the video ([4.2](#42-the-frame-tick-from-the-video)) |
| `pf8_board_core.sv` | Adds the console, and the GPU input switch: `CONTROL` bit 2 picks the CPU (1) or the PS (0) |
| `pf8_board_regs.sv` | New registers to load the console, pass keys and read its text ([4.3](#43-new-registers)) |

Keeping the PS's path costs one switch and keeps M4's tools and tests
working: `pf8-play` still plays a trace with the CPU held in reset.

*Estimated* from M3 and M4: about 19 000 LUTs (16% of the KV260's
FPGA), 38 block RAMs and 16 UltraRAM blocks. The tight spot is timing:
M3's console had 0.432 ns to spare at 100 MHz built alone, and it shares
the FPGA with M4's design now ([M5-I3](#5-investigations)).

### 4.2 The frame tick from the video

The game runs one frame per tick ([milestone 3,
4.6](milestone3.md#46-frame-timing-and-buttons)). On the FPGA, M3 made a
tick every 1 666 667 cycles. On the board the tick comes from the video
instead: the display buffer already counts video frames on the CPU's
clock (`VIDEO_FRAMES`), and a tick is that count changing.

Two reasons. The game's frames then line up with the screen's, so each
game frame is drawn early in a video frame and shown at the next swap;
and the counter can never drift from the video's 60 Hz, however close
the two clocks are.

While video is off, scanout still runs and the ticks still come.

### 4.3 New registers

Added after M4's, at offsets from `0xA000_0000`. *Tentative*; the exact
layout is settled in P1.

| Offset | Name | Access | What it does |
|---|---|---|---|
| `0x08` | `CONTROL` | read/write | M4's bits 0–1, plus bit 2: GPU input from the CPU; bit 3: CPU running (0 holds it in reset, for loading); bit 4: replay mode ([4.6](#46-replaying-a-recorded-game)) |
| `0x30` | `LOAD_ADDR` | write | Word address for the next load; bit 15 picks the cart buffer instead of program RAM |
| `0x34` | `LOAD_DATA` | write | Writes one word at `LOAD_ADDR`, then adds one to it |
| `0x38` | `SEED` | read/write | The game's random seed |
| `0x3C` | `BOOT_ADDR` | read/write | Where the CPU starts |
| `0x40` | `BUTTONS` | read/write | The 16 button wires into the console |
| `0x44` | `FRAME` | read | The console's frame ticks |
| `0x48` | `TICK_LIMIT` | read/write | In replay mode, ticks stop when `FRAME` reaches it |
| `0x4C` | `TEXT` | read | Pops one character of the game's debug text: bit 8 set if there was one |
| `0x50` | `EXIT` | read | Bit 31 set once the game has exited; its code below |
| `0x54` | `BAD_ACCESS` | read | The console's bad-access count |
| `0x58` | `TEXT_DROPPED` | read | As built: debug text lost because the queue was full |
| `0x5C` | `PRESSED` | read/write | As built (P3): presses since the last tick; a write adds bits, each tick clears them ([4.5](#45-keys-and-buttons)) |

M4's rule stays: the PS never waits on the bus. In the other direction,
the game never waits for the PS either: its debug text goes into a
512-character queue, and characters that arrive when it is full are
dropped and counted.

### 4.4 Loading and starting a cart

`pf8-run game.pf8`, run with `sudo` (it maps the registers, as
`pf8-video` does):

1. Check the cart: magic, version, size and CRC, as M3's bench does
   ([milestone 3, 4.7](milestone3.md#47-the-cart-format)).
2. Hold the GPU and the CPU in reset; the GPU input on the CPU.
3. Clear program RAM, write the `CODE` section into it and the whole
   cart into the cart buffer, and set `SEED` and `BOOT_ADDR`. 128 KB is
   32 768 register writes: *estimated* well under a second.
4. Switch the screen to the game (`pf8-video live`), release the GPU,
   then the CPU.
5. Until the game ends: pass keys ([4.5](#45-keys-and-buttons)), print
   its text, and watch for the driver taking the screen back, as
   `pf8-video watch` does.
6. When the game exits, Esc is pressed or the program is stopped: hold
   the CPU, put the console back (`pf8-video restore`), and print the
   exit code.

The design must already be loaded (`xmutil loadapp pf8`); `pf8-run`
checks the `ID` register and says so if not.

### 4.5 Keys and buttons

The same keys as the desktop (`desktop/window.c`): arrows for the
directions, Z, C or N for O, and X, V or M for X. Esc ends the game.

`pf8-run` reads the keyboard with evdev and **grabs** it while the game
runs, so the keys go only to the game and not to the login prompt on
Linux's console. It writes `BUTTONS` whenever a key goes down or up.

A short press must not be lost. The console latches `BUTTONS` at each
tick, so a press and release between two ticks would never be seen; that
is exactly what the KVM sends for a key typed through its interface
([section 2](#2-decisions-this-milestone-starts-from)). So a button reads
as pressed at a tick if it is held then, or was pressed at any time since
the last tick. As planned, the daemon kept a "pressed since" set and
cleared it when it saw `FRAME` move on. As built, the hardware keeps it
instead (`PRESSED`, cleared in the cycle of the tick): the daemon would
see the tick up to a few milliseconds late, and a tap could then count
for two frames. Keys
held in a browser arrive as separate down and up events, so holding works
as on a real keyboard.

### 4.6 Replaying a recorded game

M1's input log holds the buttons for every frame. To replay it, the
buttons for frame `n` must be in place before tick `n`, and Linux cannot
promise to be on time within a 16.7 ms frame. Replay mode removes the
race: with `CONTROL` bit 4 set, a tick only happens while `FRAME` is
below `TICK_LIMIT`. `pf8-run --replay` writes frame `n`'s buttons, then
raises `TICK_LIMIT` to `n + 1`, and waits for `FRAME` to get there. If the
PS is late, the game waits a frame; it never sees the wrong buttons. The
same idea as M3's fast mode, gated by the PS instead of the GPU.

As built, two more rules, both from bugs found on the board
([guide, 9](../console-on-board.md#9-two-bugs-found-on-the-board)): in
replay mode a tick also waits for the CPU to be in `FRAME_WAIT`, so a
tick during the game's start-up is not lost; and the daemon waits for
frame `n` to be drawn (`GPU_FLIPS`) before raising the limit.

`--replay log --stop N` stops at frame `N` and holds it on screen, so
`scripts/kvm-frame.py` can check it against the desktop's frame.

### 4.7 Testing

- **M3's console tests**, unchanged, with the GPU now outside the
  console.
- **The board bench** (`board_tb.cpp`) gains a section that does what
  `pf8-run --replay` does, through the same registers: load the game
  cart, set replay mode, feed M1's input log, and check the frames from
  the video output against the desktop's, as M4's section 5 does for
  `pf8-play`. Also: the text queue, `EXIT`, and the GPU switch with the
  CPU held. Each check is made to fail once by putting a bug in by hand,
  as in M4.
- **On the board:** replay with `--stop` at frames 1, 60, 500 and the
  last, checked through the KVM; then the whole replay at 60 fps; then
  playing by hand.

### 4.8 Files and build

| File | What |
|---|---|
| `hw/console/rtl/pf8_console.sv`, `pf8_mmio.sv` | GPU outside; video tick |
| `hw/console/rtl/pf8_console_core.sv` | New: the console without its GPU (as built; `pf8_console.sv` wraps it with `pf8_gpu_single` for M3's bench) |
| `hw/board/rtl/pf8_board_core.sv`, `pf8_board_regs.sv` | The console, the GPU switch, the new registers |
| `hw/board/fpga/build.tcl` | Adds the console's sources and the UltraRAM RAM body |
| `ps/pf8_run.c` | New: the console daemon, keys included (as built: one file) |
| `hw/board/tests/text.c` | New: the bench's program for text and exit |
| `docs/console-on-board.md` | New: the guide |

`hw/board/build.sh install` also copies the cart to
`/usr/local/share/pf8/hedgehog.pf8`.

## 5. Investigations

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| M5-I1 | Long runs of the board with the serial console recorded: does the freeze M4 saw once happen again, and why ([milestone 4, M4-I2](milestone4.md#5-investigations)) | The board froze once in about 3 ½ hours of M4's soak tests, cause unknown | Throughout. *Partly answered:* it did not happen again. The board ran 3 ½ hours from power-on with automatic updates off, including a 1 h 51 min soak (364 plays) with the serial console recorded: no problem, nothing on the console. Its cause is still unknown, so it stays a watch item, carried to M6 |
| M5-I2 | Unplug and replug the KVM's HDMI while live (M4-I1, not done) | A reconnected monitor should get the picture back | Not done: it needs a person at the board. Carried to M6 |
| M5-I3 | Does the whole design meet 100 MHz on the board | M3's console had 0.432 ns to spare alone; if it misses, M3-Q5's 50 MHz fallback | P1. *Answered:* yes, with +0.348 ns and then +0.082 ns in two builds; the slowest path is inside the FPU, as in M3 ([guide, 8](../console-on-board.md#8-size-and-timing)) |
| M5-I4 | How long a key takes from the KVM to the screen: on the board, from the evdev event's time to the frame that shows it; then by eye through the web page | Whether playing through the KVM feels playable | P4. *Answered*, apart from by eye: on the board, 17–33 ms from the key event to its frame going on screen (mean 26), plus about 14 ms of scanout to the hedgehog's row; the KVM delivers a key in 58–89 ms, and a key shows in its snapshots after 157–404 ms (median 252). Most of the delay is the KVM's ([guide, 5.3](../console-on-board.md#53-how-long-a-key-takes-to-reach-the-screen)) |

## 6. Open questions

None open. M5-Q1 to M5-Q3 are answered
([section 2](#2-decisions-this-milestone-starts-from)).
