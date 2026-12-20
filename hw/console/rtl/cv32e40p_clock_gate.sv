// CV32E40P's clock gate, as the console builds it: no gate at all. The core
// asks for one in two places, and the console needs neither:
//
//   - the sleep unit stops the core's clock while it sleeps (after a `wfi`,
//     or before fetching is enabled). The console never sleeps: fetching is
//     always enabled, and a game has no reason to run `wfi`. If one did,
//     the core would still wait for an interrupt as it should; its clock
//     would just keep running while it waits.
//   - cv32e40p_top stops the FPU's clock while the FPU has nothing to do.
//     The FPU library (FPnew) works on a free-running clock, as it does in
//     other cores.
//
// So the gate only saves power, and passing the clock straight through
// keeps every part of the console on one clock. On the FPGA that matters:
// a gate there is a clock buffer (BUFGCE) after the main one, and the core's
// clock then arrives about 1.1 ns after the RAMs' clock, out of a 10 ns
// cycle. P6 measured both (docs/console-hardware.md, section 10): with the
// gate, 0.211 ns to spare at 100 MHz; without it, 0.432 ns. The game plays
// identically either way, cycle for cycle.
//
// This file replaces both the core's simulation model (bhv/, a latch) and
// any FPGA version, so simulation and the FPGA build use the same thing.
module cv32e40p_clock_gate (
    input  logic clk_i,
    input  logic en_i,           // unused: the clock always runs
    input  logic scan_cg_en_i,   // unused
    output logic clk_o
);
    assign clk_o = clk_i;
endmodule
