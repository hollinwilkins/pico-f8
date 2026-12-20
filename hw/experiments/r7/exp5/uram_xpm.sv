// M3-I6, what works: 128 KB of program RAM in UltraRAM through AMD's XPM
// memory macro (xpm_memory_tdpram). Port A reads instructions; port B reads
// and writes data with byte enables. Both answer one cycle after they are
// asked ("no change" mode: a write cycle doesn't read). Vivado only: XPM
// is a Vivado library, so simulation needs a plain SystemVerilog model.
// Built by uram.tcl: 8 UltraRAM blocks, 1 LUT, 7.35 ns slack at 100 MHz.
module r7_uram (input logic clk,
    input logic a_en, input logic [14:0] a_addr, output logic [31:0] a_rdata,
    input logic b_en, input logic [3:0] b_we, input logic [14:0] b_addr, input logic [31:0] b_wdata, output logic [31:0] b_rdata);
    xpm_memory_tdpram #(
        .MEMORY_SIZE(32768 * 32), .MEMORY_PRIMITIVE("ultra"), .CLOCKING_MODE("common_clock"),
        .WRITE_DATA_WIDTH_A(32), .READ_DATA_WIDTH_A(32), .BYTE_WRITE_WIDTH_A(8), .ADDR_WIDTH_A(15),
        .WRITE_DATA_WIDTH_B(32), .READ_DATA_WIDTH_B(32), .BYTE_WRITE_WIDTH_B(8), .ADDR_WIDTH_B(15),
        .READ_LATENCY_A(1), .READ_LATENCY_B(1), .WRITE_MODE_A("no_change"), .WRITE_MODE_B("no_change"),
        .MEMORY_INIT_FILE("none"), .USE_MEM_INIT(0)
    ) mem (
        .clka(clk), .ena(a_en), .wea(4'b0), .addra(a_addr), .dina(32'b0), .douta(a_rdata),
        .clkb(clk), .enb(b_en), .web(b_we), .addrb(b_addr), .dinb(b_wdata), .doutb(b_rdata),
        .rsta(1'b0), .rstb(1'b0), .regcea(1'b1), .regceb(1'b1), .sleep(1'b0),
        .injectsbiterra(1'b0), .injectdbiterra(1'b0), .injectsbiterrb(1'b0), .injectdbiterrb(1'b0),
        .sbiterra(), .dbiterra(), .sbiterrb(), .dbiterrb());
endmodule
