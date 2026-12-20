// The board design without the parts only Vivado knows (milestone 4): the
// registers, the GPU, the display buffer and scanout. pf8_board.sv adds the
// PS and the pixel clock around it; the Verilator bench (board_tb.cpp)
// drives it directly. docs/video-hardware.md explains it.
module pf8_board_core (
    // The 100 MHz clock (pl_clk0) and its reset, from the PS.
    input  logic        clk,
    input  logic        rst_n,

    // AXI4-Lite from the PS (M_AXI_HPM0_FPD through the SmartConnect).
    input  logic [15:0] awaddr,
    input  logic        awvalid,
    output logic        awready,
    input  logic [31:0] wdata,
    input  logic [3:0]  wstrb,
    input  logic        wvalid,
    output logic        wready,
    output logic [1:0]  bresp,
    output logic        bvalid,
    input  logic        bready,
    input  logic [15:0] araddr,
    input  logic        arvalid,
    output logic        arready,
    output logic [31:0] rdata,
    output logic [1:0]  rresp,
    output logic        rvalid,
    input  logic        rready,

    // The 74.25 MHz pixel clock, its reset, and whether the MMCM making it
    // is locked.
    input  logic        pclk,
    input  logic        preset,
    input  logic        locked,

    // Live video, to the DisplayPort controller.
    output logic        hsync,
    output logic        vsync,
    output logic        de,
    output logic [35:0] pixel
);
    logic [31:0] control, cmd_data, rb_data, flips, errors, shown, frames;
    logic        cmd_push, cmd_full, rb_pop, rb_empty, idle;
    logic [9:0]  cmd_count;
    logic        gpu_reset;

    pf8_board_regs regs (
        .clk, .rst_n,
        .awaddr, .awvalid, .awready, .wdata, .wstrb, .wvalid, .wready, .bresp, .bvalid, .bready,
        .araddr, .arvalid, .arready, .rdata, .rresp, .rvalid, .rready,
        .control, .locked,
        .cmd_push, .cmd_data, .cmd_full(cmd_full || gpu_reset),
        .cmd_count(gpu_reset ? 10'd512 : cmd_count), .rb_pop, .rb_data, .rb_empty,
        .idle, .flips, .errors, .shown, .frames);

    // CONTROL bit 1 holds the GPU, and the display buffer's GPU side, in
    // reset: a fresh start for each game, with no FPGA reload. The registers
    // themselves reset only with the PS. Words written to GPU_CMD while the
    // GPU is held are dropped, and counted; GPU_FREE reads 0 meanwhile.
    always_ff @(posedge clk) gpu_reset <= !rst_n || control[1];

    logic        disp_we;
    logic [12:0] disp_addr, raddr;
    logic [7:0]  disp_wdata, pdata;
    logic [63:0] disp_pal, ppal;
    logic        frame_end;

    pf8_gpu gpu (
        .clk, .reset(gpu_reset), .cmd_push, .cmd_data, .cmd_full, .cmd_count,
        .rb_pop, .rb_data, .rb_empty,
        .idle, .flips, .errors, .disp_we, .disp_addr, .disp_wdata, .disp_pal);

    pf8_dispbuf dispbuf (
        .clk, .reset(gpu_reset), .we(disp_we), .waddr(disp_addr), .wdata(disp_wdata),
        .flips, .pal(disp_pal), .shown, .frames,
        .pclk, .preset, .raddr, .rdata(pdata), .ppal, .frame_end);

    // video_on crosses to the pixel clock inside scanout (two flip-flops).
    pf8_scanout scanout (
        .clk(pclk), .reset(preset), .video_on(control[0]), .raddr, .rdata(pdata), .pal(ppal),
        .frame_end, .hsync, .vsync, .de, .pixel);
endmodule
