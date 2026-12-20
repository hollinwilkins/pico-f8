# Milestone 6: sound

Status: outline only, not designed yet. Research R9 comes first, then this
milestone is designed at the check-in after M5. Everything below is *from
Claude, tentative* unless marked otherwise.

Labels are explained in [overview.md](overview.md).

## Contents

- [1. Goal](#1-goal)
- [2. Decisions this milestone starts from](#2-decisions-this-milestone-starts-from)
- [3. Phases (outline)](#3-phases-outline)
- [4. Research needed first](#4-research-needed-first)
- [5. Open questions](#5-open-questions)

## 1. Goal

*From user:* sound matters, and it is the last milestone of the first
version.

Done when: the game on the board plays its sound effects and music over
HDMI.

![The game drives the sound unit; its sample stream goes to a WAV file in simulation, to DisplayPort live audio on the board, or to a Pmod DAC as a fallback](img/m6-sound.svg)

## 2. Decisions this milestone starts from

- *From architecture draft:* a hardware sound unit with PICO-8's SFX and
  music model, a mono 22 050 Hz sample stream, sent to HDMI through the
  DisplayPort controller's live audio input, with a Pmod I2S2 DAC as the
  fallback.
- *From user:* only what the game needs is built for the first version.

## 3. Phases (outline)

1. R9 research.
2. Sound in the reference model and the desktop runtime; the game's sounds.
3. Sound unit in simulation, compared with the reference model's samples.
4. Live audio on the board.

## 4. Research needed first

R9, before this milestone is designed: which parts of PICO-8's sound model
the game needs, the live audio input of the DisplayPort controller, and
whether the board's DP-to-HDMI converter (STDP4320) passes audio through.

## 5. Open questions

None yet; raised at the check-in after M5.

Carried from M5, to be placed in this milestone's investigations at its
design ([milestone 5, 5](milestone5.md#5-investigations)):

- M5-I1: the board froze once in M4 (cause unknown) and not since, in
  M5's long runs. Keep recording the serial console during long runs.
- M5-I2: unplug and replug the KVM's HDMI while the game is live; needs
  a person at the board.
