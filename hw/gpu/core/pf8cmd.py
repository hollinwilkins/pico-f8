"""The GPU command encoding, read from the C header the SDK and the reference
model use (sdk/include/pf8g_cmd.h), so the hardware cannot drift from them.

  OP["CLS"] == 0x02, CONST["SCREEN_BASE"] == 0x6000, and so on.
"""
import pathlib
import re

HEADER = pathlib.Path(__file__).resolve().parents[3] / "sdk" / "include" / "pf8g_cmd.h"

_text = HEADER.read_text()

# Opcodes: "PF8G_OP_CLS = 0x02,"
OP = {name: int(value, 0) for name, value in re.findall(r"PF8G_OP_(\w+)\s*=\s*(0x[0-9A-Fa-f]+)", _text)}

# Constants: "#define PF8G_SCREEN_BASE 0x6000"
CONST = {
    name: int(value.rstrip("uU"), 0)
    for name, value in re.findall(r"#define PF8G_(\w+)\s+(0x[0-9A-Fa-f]+u?|\d+u?)\b", _text)
}

# Argument words each opcode must have, as the reference model checks them
# (refmodel/pf8ref.c, expected_args). VRAM_WRITE has at least two.
ARGS = {
    "RESET": 0, "CLS": 0, "SET_COLOR": 0, "PAL": 0, "PAL_RESET": 0, "PALT": 0, "FLIP": 0,
    "CAMERA": 1,
    "RECT": 2, "RECTFILL": 2, "SPR": 2, "GLYPH": 2, "VRAM_READ": 2,
    "MAP": 3,
}

assert set(ARGS) | {"VRAM_WRITE"} == set(OP), "pf8cmd.ARGS is out of step with pf8g_cmd.h"
