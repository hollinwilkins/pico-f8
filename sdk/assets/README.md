# SDK assets

- `pf8_font.png`: the default font. It starts from PICO-8's font image,
  <https://www.lexaloffle.com/gfx/pico8_font.png>, which the PICO-8 FAQ
  releases under CC-0
  ([R1](../../docs/research/r1-pico8-behaviour.md#3-what-we-may-reuse)).
  Changed for pico-f8: PICO-8's capitals (its codes 97–122) moved to codes
  65–90, replacing its small capitals, and new lower-case letters drawn for
  pico-f8 fill 97–122. `tools/pf8asset font` converts it into the SDK's
  default font at build time.
