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

| ID | Investigation | Why it matters | When |
|---|---|---|---|
| M5-I1 | Long runs of the board with the serial console recorded: does the freeze M4 saw once happen again, and why ([milestone 4, M4-I2](milestone4.md#5-investigations)) | The board froze once in about 3 ½ hours of M4's soak tests, cause unknown | Throughout |
| M5-I2 | Unplug and replug the KVM's HDMI while live (M4-I1, not done) | A reconnected monitor should get the picture back | When someone is at the board |

## 5. Open questions

None yet; raised at the check-in after M4.

Settled before the check-in: Ubuntu's automatic updates (and snap
refreshes) are turned off on the board *(from user, 2026-12-20)*. They
were installing packages just before M4's freeze, and they changed the
kernel during M4 (6.8.0-1015 to 6.8.0-1036), which the switch to live
video depends on. The board stays on 6.8.0-1036; how it was done and how
to undo it is in the
[guide, 12](../video-hardware.md#12-setting-up-the-board).
