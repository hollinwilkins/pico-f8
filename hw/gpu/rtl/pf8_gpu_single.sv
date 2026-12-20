// The GPU with a single display buffer on its own clock: the GPU as M2
// built and tested it. The GPU's own test bench and FPGA check use it, and
// so does the console (M3). The board (M4) instead gives the GPU a two-bank
// buffer that scanout reads on the pixel clock (hw/video/rtl/pf8_dispbuf.sv).
module pf8_gpu_single (
    input  logic        clk,
    input  logic        reset,
    input  logic        cmd_push,
    input  logic [31:0] cmd_data,
    output logic        cmd_full,
    input  logic        rb_pop,
    output logic [31:0] rb_data,
    output logic        rb_empty,
    output logic        idle,
    output logic [31:0] flips,
    output logic [31:0] errors,
    output logic [63:0] disp_pal
);
    logic        disp_we;
    logic [12:0] disp_addr;
    logic [7:0]  disp_wdata;

    pf8_gpu gpu (
        .clk, .reset, .cmd_push, .cmd_data, .cmd_full, .cmd_count(), .rb_pop, .rb_data, .rb_empty,
        .idle, .flips, .errors, .disp_we, .disp_addr, .disp_wdata, .disp_pal);

    // The last finished frame, 8 KB. Nothing reads it here, and Vivado would
    // delete it as unused: dont_touch keeps it, so FPGA build checks count
    // its block RAM.
    (* dont_touch = "true" *)
    pf8_ram #(.WIDTH(8), .ADDR_BITS(13)) display (
        .clk, .reset,
        .addr0(disp_addr), .content_en(disp_we), .write_en(disp_we),
        .write_data(disp_wdata), .read_data(), .done());
endmodule
