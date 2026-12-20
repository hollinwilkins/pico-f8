// CV32E40P's clock gate for the FPGA (R3-I2): AMD's global clock buffer with
// an enable, instead of the latch the simulation model uses.
module cv32e40p_clock_gate (
    input  logic clk_i,
    input  logic en_i,
    input  logic scan_cg_en_i,
    output logic clk_o
);
    BUFGCE #(.CE_TYPE("SYNC")) gate (.I(clk_i), .CE(en_i | scan_cg_en_i), .O(clk_o));
endmodule
