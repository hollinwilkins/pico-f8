// A RAM of 32-bit words with two ports and byte writes: program RAM and the
// cart buffer are each one of these (docs/console-hardware.md).
//
// Each port, on a clock edge where `en` is high:
//   - we == 0: reads; `rdata` holds the word from the next cycle on.
//   - we != 0: writes the bytes whose `we` bit is set; `rdata` keeps its
//     old value ("no change", the only mode UltraRAM offers).
// Both ports may work in the same cycle on different words.
//
// This is the body Verilator reads. The FPGA build reads
// hw/console/fpga/pf8_ram2p_xpm.sv instead: the same ports, built from
// UltraRAM by Vivado's xpm_memory_tdpram macro (research R7, section 9).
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
    logic [31:0] mem [0:(1 << ADDR_BITS) - 1];

    always_ff @(posedge clk) begin
        if (a_en) begin
            if (a_we == 4'b0) a_rdata <= mem[a_addr];
            for (int i = 0; i < 4; i++)
                if (a_we[i]) mem[a_addr][8*i +: 8] <= a_wdata[8*i +: 8];
        end
        if (b_en) begin
            if (b_we == 4'b0) b_rdata <= mem[b_addr];
            for (int i = 0; i < 4; i++)
                if (b_we[i]) mem[b_addr][8*i +: 8] <= b_wdata[8*i +: 8];
        end
    end
endmodule
