// The board design without the parts only Vivado knows (milestones 4 and 5):
// the registers, the console's CPU and RAMs, the GPU, the display buffer and
// scanout. pf8_board.sv adds the PS and the pixel clock around it; the
// test bench (board_tb.cpp, in Verilator) drives it directly. docs/video-hardware.md
// and docs/console-on-board.md explain it.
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

    // CONTROL bit 1 holds the GPU, the display buffer's GPU side and the
    // console in reset: a fresh start for each game, with no FPGA reload.
    // The registers themselves reset only with the PS. Words written to
    // GPU_CMD while the GPU is held are dropped, and counted; GPU_FREE reads
    // 0 meanwhile.
    //
    // gpu_reset starts low and run_q high, and both change at the first
    // clock edge of the PS's reset: the CPU's reset (both together) then
    // falls once in simulation too, which its flip-flops need (research R7,
    // section 4; pf8_console_core.sv).
    logic gpu_reset = 1'b0, run_q = 1'b1;
    always_ff @(posedge clk) begin
        gpu_reset <= !rst_n || control[1];
        run_q     <= control[3];
    end

    // ---- which side feeds the GPU: the PS (GPU_CMD) or the CPU -------------------
    // The side not chosen sees a full command FIFO and an empty read-back
    // FIFO: the PS's words are dropped and counted, the CPU waits.
    logic        from_cpu;
    logic        p_push, p_rb_pop, c_push, c_rb_pop;
    logic [31:0] p_data, c_data;
    assign from_cpu = control[2];
    assign cmd_push = from_cpu ? c_push   : p_push;
    assign cmd_data = from_cpu ? c_data   : p_data;
    assign rb_pop   = from_cpu ? c_rb_pop : p_rb_pop;

    // ---- the console's side of the registers --------------------------------------
    logic        load_en, load_cart, text_pop, text_empty, debug_valid, exit_valid, exited;
    logic [14:0] load_addr;
    logic [31:0] load_data, seed, boot_addr, tick_limit, frame, exit_code, bad_access, text_dropped;
    logic [30:0] exit_saved;
    logic [15:0] buttons, pressed;
    logic        pressed_set, frame_tick;
    logic [7:0]  text_char, debug_char;
    logic        text_full;

    pf8_board_regs regs (
        .clk, .rst_n,
        .awaddr, .awvalid, .awready, .wdata, .wstrb, .wvalid, .wready, .bresp, .bvalid, .bready,
        .araddr, .arvalid, .arready, .rdata, .rresp, .rvalid, .rready,
        .control, .locked,
        .cmd_push(p_push), .cmd_data(p_data), .cmd_full(cmd_full || gpu_reset || from_cpu),
        .cmd_count(gpu_reset || from_cpu ? 10'd512 : cmd_count), .rb_pop(p_rb_pop), .rb_data,
        .rb_empty(rb_empty || from_cpu),
        .idle, .flips, .errors, .shown, .frames,
        .load_en, .load_cart, .load_addr, .load_data, .seed, .boot_addr, .buttons, .pressed_set, .pressed,
        .tick_limit,
        .frame, .text_pop, .text_char, .text_empty, .text_dropped,
        .exited, .exit_code(exit_saved), .bad_access);

    // ---- the console: the CPU, its RAMs, its bus and registers -----------------------
    // A tick at each new picture: VIDEO_FRAMES (already on this clock) moving
    // on. In replay mode (CONTROL bit 4), only while FRAME is below
    // TICK_LIMIT, and only while the CPU is waiting for it: a tick that came
    // while the game was still busy (starting up, say) would be lost, and
    // the replay would wait for the game for ever.
    logic [31:0] frames_q;
    logic        video_tick;
    always_ff @(posedge clk) frames_q <= frames;
    assign video_tick = frames != frames_q;

    pf8_console_core console (
        .clk, .rst_n(!gpu_reset),
        .run(run_q), .load_en, .load_cart, .load_addr, .load_data, .seed, .boot_addr,
        .frame_fast(1'b0), .frame_period(32'd1666667), .frame_video(1'b1), .video_tick,
        .tick_allow(!control[4] || frame < tick_limit), .tick_waiting(control[4]), .frame, .frame_tick,
        .buttons(buttons | pressed),
        .gpu_cmd_push(c_push), .gpu_cmd_data(c_data), .gpu_cmd_full(cmd_full || gpu_reset || !from_cpu),
        .gpu_rb_pop(c_rb_pop), .gpu_rb_data(rb_data), .gpu_rb_empty(rb_empty || !from_cpu),
        .gpu_idle(idle), .gpu_flips(flips),
        .debug_valid, .debug_char, .exit_valid, .exit_code, .bad_access,
        .cpu_wait_gpu(), .cpu_wait_frame());

    // The game's debug text waits here for the PS. The game never waits for
    // it: a character that finds the queue full is dropped and counted.
    pf8_fifo #(.WIDTH(8), .DEPTH_LOG2(9)) text (
        .clk, .reset(gpu_reset),
        .push(debug_valid && !text_full), .push_data(debug_char), .full(text_full),
        .pop(text_pop), .pop_data(text_char), .empty(text_empty), .count());

    // PRESSED: presses since the last tick. A tick latches BUTTONS | PRESSED
    // and clears PRESSED in the same cycle; a press written in that very
    // cycle is kept, for the next tick.
    always_ff @(posedge clk) begin
        if (gpu_reset) begin
            text_dropped <= '0; exited <= 1'b0; exit_saved <= '0; pressed <= '0;
        end else begin
            pressed <= (frame_tick ? 16'h0 : pressed) | (pressed_set ? load_data[15:0] : 16'h0);
            if (debug_valid && text_full) text_dropped <= text_dropped + 1;
            if (exit_valid && !exited) begin
                exited <= 1'b1;
                exit_saved <= exit_code[30:0];
            end
        end
    end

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
