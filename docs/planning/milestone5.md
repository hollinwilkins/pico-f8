# Milestone 5: the game on the board

Status: outline only, not designed yet. It will be designed at the check-in
after M4. Everything below is *from Claude, tentative* unless marked
otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases (outline)](#3-phases-outline)
- [4. Investigations](#4-investigations)
- [5. Open questions](#5-open-questions)

## 1. Goal

*From user:* run the game on the board: the RISC-V processor in the PL,
the console daemon on the PS, keyboard input.

Done when: the game is playable on HDMI with the keyboard.

![The console daemon loads the cart and passes keyboard input to the CPU subsystem over AXI; the GPU and scanout send live video to HDMI](img/m5-game-board.svg)

## 2. Decisions this milestone starts from

- *From user:* keyboard only, read on the PS; the KVM's keyboard counts.
- *From architecture draft:* the PS console daemon loads the PL design and
  the cart, releases the processor from reset, and forwards input.
- *From research:* Linux reaches the PL's registers through UIO, and
  keyboards are evdev devices
  ([R4 section 6](../research/r4-kv260-workflow.md#6-talking-to-the-pl-from-linux)).

## 3. Phases (outline)

1. M3's CPU subsystem in the board design alongside the M4 GPU and scanout.
2. Console daemon: load the design, copy the `.pf8` code and cart into the
   PL, release reset, print debug output.
3. Keyboard: read evdev events, write button bits to the input register.
4. Play the game on HDMI; replay M1's input log on the board and check
   frames through the KVM.

## 4. Investigations

None yet.

## 5. Open questions

None yet; raised at the check-in after M4.
