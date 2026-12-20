// The FPGA body of pf8_ram2p (rtl/pf8_ram2p.sv has the simulation body and
// the description of the ports): the same module and ports, built from
// UltraRAM by AMD's XPM memory macro, xpm_memory_tdpram. Research R7,
// section 9, found this is the way Vivado makes 128 KB of two-port RAM with
// byte writes into UltraRAM (experiment 5: 8 blocks, 7.35 ns spare at
// 100 MHz). Vivado only: Verilator cannot read XPM.
//
// Read latency 1 and "no_change" on both ports, as in the simulation body:
// a read gives the word on the next cycle, and a write leaves rdata as it
// was.
module pf8_ram2p #(
    parameter int ADDR_BITS = 15             // 2^15 words = 128 KB
) (
    input  logic                 clk,

    input  logic                 a_en,
    input  logic [3:0]           a_we,
    input  logic [ADDR_BITS-1:0] a_addr,
    input  logic [31:0]          a_wdata,
    output logic [31:0]          a_rdata,

    input  logic                 b_en,
    input  logic [3:0]           b_we,
    input  logic [ADDR_BITS-1:0] b_addr,
    input  logic [31:0]          b_wdata,
    output logic [31:0]          b_rdata
);
    xpm_memory_tdpram #(
        .MEMORY_SIZE       ((1 << ADDR_BITS) * 32),   // in bits
        .MEMORY_PRIMITIVE  ("ultra"),
        .CLOCKING_MODE     ("common_clock"),
        .WRITE_DATA_WIDTH_A(32), .READ_DATA_WIDTH_A(32), .BYTE_WRITE_WIDTH_A(8), .ADDR_WIDTH_A(ADDR_BITS),
        .WRITE_DATA_WIDTH_B(32), .READ_DATA_WIDTH_B(32), .BYTE_WRITE_WIDTH_B(8), .ADDR_WIDTH_B(ADDR_BITS),
        .READ_LATENCY_A    (1), .READ_LATENCY_B(1),
        .WRITE_MODE_A      ("no_change"), .WRITE_MODE_B("no_change"),
        .MEMORY_INIT_FILE  ("none"), .USE_MEM_INIT(0)
    ) mem (
        .clka(clk), .ena(a_en), .wea(a_we), .addra(a_addr), .dina(a_wdata), .douta(a_rdata),
        .clkb(clk), .enb(b_en), .web(b_we), .addrb(b_addr), .dinb(b_wdata), .doutb(b_rdata),
        .rsta(1'b0), .rstb(1'b0), .regcea(1'b1), .regceb(1'b1), .sleep(1'b0),
        .injectsbiterra(1'b0), .injectdbiterra(1'b0), .injectsbiterrb(1'b0), .injectdbiterrb(1'b0),
        .sbiterra(), .dbiterra(), .sbiterrb(), .dbiterrb());
endmodule
