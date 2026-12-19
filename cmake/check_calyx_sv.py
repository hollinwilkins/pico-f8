"""Checks SystemVerilog made by the Calyx compiler for wires it left undriven.

In P4 of milestone 2 the compiler dropped the driver of a wire that chose
between two values (two guarded assignments) while still reading the wire
elsewhere; in simulation the wire read 0 and sprites drew from the wrong
place. This check fails the build if any std_wire is read but never
assigned, so that kind of miscompile can't pass unnoticed.

    python3 check_calyx_sv.py design.sv
"""
import re
import sys

text = open(sys.argv[1]).read()
bad = []
for name in re.findall(r"^std_wire\s*#\s*\(\s*\.WIDTH\(\d+\)\s*\)\s*(\w+)\s*\(", text, re.M):
    driven = re.search(rf"^\s*assign\s+{name}_in\s*=", text, re.M)
    # Read anywhere except its own port list (".out(name_out)") and declaration.
    reads = [l for l in re.findall(rf"^.*\b{name}_out\b.*$", text, re.M)
             if not re.match(rf"\s*(\.out\({name}_out\)|logic\b)", l)]
    if reads and not driven:
        bad.append(name)
if bad:
    sys.exit(f"{sys.argv[1]}: wires read but never driven (Calyx miscompile): {', '.join(bad)}")
