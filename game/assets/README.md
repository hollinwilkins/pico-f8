# Game assets

- `sprites.png`: the 128x128 sprite sheet. Only the 16 palette colours may be
  used (colour 0 is transparent when drawn). Sprite `n` is the 8x8 square at
  column `n % 16`, row `n / 16`.
- `map.txt`: the map as a text grid, one character per cell, with a legend
  of `= <character> <sprite>` lines before the line `grid`.
- `flags.txt`: sprite flags, one line per sprite: `<sprite>: <flag> ...`.

The build turns these into C data with `tools/pf8asset` and renders the map
with its sprites to `build-*/game/hedgehog_map.png` for review.
