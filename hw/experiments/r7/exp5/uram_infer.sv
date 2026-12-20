// M3-I6, first try: program RAM in UltraRAM, inferred from plain SystemVerilog.
// 128 KB as 32 768 words of 32 bits, two
// ports: A reads instructions, B reads and writes data with byte enables
// (CV32E40P's data port). Each answers one cycle after it is asked, as the
// OBI test bench assumes. Built by uram.tcl with Vivado: REFUSED as
// UltraRAM ("invalid write mode") and built from 32 block RAMs instead.
// Two ports plus byte writes is what Vivado 2026.2 will not infer, even
// from its own UltraRAM template; see uram_xpm.sv for what works.
module r7_uram #(
    parameter int WORDS_LOG2 = 15          // 2^15 words = 128 KB
) (
    input  logic                  clk,
    input  logic                  a_en,
    input  logic [WORDS_LOG2-1:0] a_addr,
    output logic [31:0]           a_rdata,
    input  logic                  b_en,
    input  logic [3:0]            b_we,    // one bit per byte
    input  logic [WORDS_LOG2-1:0] b_addr,
    input  logic [31:0]           b_wdata,
    output logic [31:0]           b_rdata
);
    (* ram_style = "ultra" *) logic [31:0] mem[2**WORDS_LOG2];

    always_ff @(posedge clk)
        if (a_en) a_rdata <= mem[a_addr];

    // UltraRAM only supports "no change" mode: a write cycle doesn't read
    // (b_rdata keeps its old value). The CPU never needs data back from a
    // store, so that costs nothing. Write and read are separate blocks, as
    // in Vivado's UltraRAM template; written any other way, Vivado falls
    // back to block RAM ("invalid write mode").
    always_ff @(posedge clk)
        if (b_en)
            for (int i = 0; i < 4; i++)
                if (b_we[i]) mem[b_addr][8*i +: 8] <= b_wdata[8*i +: 8];

    always_ff @(posedge clk)
        if (b_en && !(|b_we)) b_rdata <= mem[b_addr];
endmodule
