// The video path in simulation (milestone 4, P1): the GPU, the two-clock
// display buffer and scanout, as the board will connect them, with both
// clocks and resets coming from the test bench (video_tb.cpp).
module pf8_video_sim (
    // The GPU's clock (100 MHz on the board).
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
    output logic [31:0] shown,      // flip number of the frame on screen
    output logic [31:0] frames,     // video frames finished
    input  logic        video_on,

    // The pixel clock (74.25 MHz on the board).
    input  logic        pclk,
    input  logic        preset,
    output logic        hsync,
    output logic        vsync,
    output logic        de,
    output logic [35:0] pixel
);
    logic        disp_we;
    logic [12:0] disp_addr, raddr;
    logic [7:0]  disp_wdata, rdata;
    logic [63:0] disp_pal, ppal;
    logic        frame_end;

    pf8_gpu gpu (
        .clk, .reset, .cmd_push, .cmd_data, .cmd_full, .cmd_count(), .rb_pop, .rb_data, .rb_empty,
        .idle, .flips, .errors, .disp_we, .disp_addr, .disp_wdata, .disp_pal);

    pf8_dispbuf dispbuf (
        .clk, .reset, .we(disp_we), .waddr(disp_addr), .wdata(disp_wdata),
        .flips, .pal(disp_pal), .shown, .frames,
        .pclk, .preset, .raddr, .rdata, .ppal, .frame_end);

    pf8_scanout scanout (
        .clk(pclk), .reset(preset), .video_on, .raddr, .rdata, .pal(ppal), .frame_end,
        .hsync, .vsync, .de, .pixel);
endmodule
