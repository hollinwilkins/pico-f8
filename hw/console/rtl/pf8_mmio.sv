// The console's registers at 0x1000_0000 (docs/console-hardware.md,
// "Registers"; the table is in docs/planning/milestone3.md, section 4.3),
// with the frame timer and the button latch.
//
// Registers are whole 32-bit words; use 32-bit loads and stores (a byte
// store writes the whole register with whatever is on the other lanes).
// A read of a write-only register, a write to a read-only one, or any
// unused offset is a bad access: it is counted in BAD_ACCESS, a read
// returns 0, and a write does nothing.
//
// Requests come from pf8_bus. A request is accepted when io_req and io_gnt
// are both high; for a read, io_rdata holds the answer from the next cycle.
// Three registers make the core wait by holding io_gnt low: GPU_CMD while
// the GPU's command FIFO is full, GPU_READ while its read-back FIFO is
// empty, and FRAME_WAIT until the next frame tick.
module pf8_mmio (
    input  logic        clk,
    input  logic        rst_n,

    input  logic        io_req,
    input  logic        io_we,
    input  logic [3:0]  io_reg,
    input  logic [31:0] io_wdata,
    output logic        io_gnt,
    output logic [31:0] io_rdata,

    // Bad accesses the bus saw this cycle.
    input  logic        i_bad,
    input  logic        d_bad,

    // The GPU (pf8_gpu.sv).
    output logic        gpu_cmd_push,
    output logic [31:0] gpu_cmd_data,
    input  logic        gpu_cmd_full,
    output logic        gpu_rb_pop,
    input  logic [31:0] gpu_rb_data,
    input  logic        gpu_rb_empty,
    input  logic        gpu_idle,
    input  logic [31:0] gpu_flips,

    // Frame timing. frame_fast high: a tick as soon as the core waits in
    // FRAME_WAIT and the GPU is idle (simulation). Else frame_video high: a
    // tick whenever video_tick is high, once per video frame (the board,
    // milestone 5). Else a tick every frame_period cycles (1 666 667 is 60
    // per second at 100 MHz). In every mode a tick only happens while
    // tick_allow is high, and, with tick_waiting high, only while the core
    // is waiting in FRAME_WAIT, so that no tick is ever missed. The board
    // uses both to replay a recording a frame at a time (milestone 5, 4.6).
    input  logic        frame_fast,
    input  logic [31:0] frame_period,
    input  logic        frame_video,
    input  logic        video_tick,
    input  logic        tick_allow,
    input  logic        tick_waiting,
    output logic [31:0] frame,          // ticks since reset
    output logic        frame_tick,     // high in the cycle of each tick

    // Buttons from outside: player 0 in bits 7:0, player 1 in 15:8.
    // Copied into BUTTONS at each tick.
    input  logic [15:0] buttons,

    // Set by the loader.
    input  logic [31:0] seed,

    // To the test bench (and, from M5, the PS).
    output logic        debug_valid,
    output logic [7:0]  debug_char,
    output logic        exit_valid,
    output logic [31:0] exit_code,
    output logic [31:0] bad_access,

    // What the core is waiting for this cycle, if anything, for measuring:
    // a register of the GPU's (FIFO full, no read-back word yet), or the
    // frame tick in FRAME_WAIT.
    output logic        cpu_wait_gpu,
    output logic        cpu_wait_frame
);
    // Register numbers: byte offset / 4.
    localparam logic [3:0] R_GPU_CMD    = 4'h0;   // 0x00 write, waits while the FIFO is full
    localparam logic [3:0] R_GPU_READ   = 4'h1;   // 0x04 read, waits while there is no word
    localparam logic [3:0] R_GPU_STATUS = 4'h2;   // 0x08 read
    localparam logic [3:0] R_GPU_FLIPS  = 4'h3;   // 0x0C read
    localparam logic [3:0] R_BUTTONS    = 4'h4;   // 0x10 read
    localparam logic [3:0] R_FRAME      = 4'h5;   // 0x14 read
    localparam logic [3:0] R_FRAME_WAIT = 4'h6;   // 0x18 read, waits for the next tick
    localparam logic [3:0] R_SEED       = 4'h7;   // 0x1C read
    localparam logic [3:0] R_CYCLES     = 4'h8;   // 0x20 read
    localparam logic [3:0] R_DEBUG_CHAR = 4'h9;   // 0x24 write
    localparam logic [3:0] R_EXIT       = 4'hA;   // 0x28 write
    localparam logic [3:0] R_BAD_ACCESS = 4'hB;   // 0x2C read

    logic [31:0] cycles, timer;
    logic [15:0] buttons_q;

    // ---- the frame tick --------------------------------------------------------------
    // In fast mode the GPU's idle flag must mean it has finished: it never
    // goes high and then low again without a new command word (the test
    // bench checks that on every cycle).
    logic waiting, tick;
    assign waiting = io_req && !io_we && io_reg == R_FRAME_WAIT;
    // The timer compares with >= so that a tick held back by tick_allow
    // happens as soon as it is allowed.
    assign tick = tick_allow && (waiting || !tick_waiting)
                             && (frame_fast  ? waiting && gpu_idle
                               : frame_video ? video_tick
                               : timer >= frame_period - 32'd1);

    // ---- is this request a real register; what does a read return; may it go now? ----
    logic        ok, ready;
    logic [31:0] value;
    always_comb begin
        ok    = 1'b0;
        ready = 1'b1;
        value = 32'h0;
        case (io_reg)
            R_GPU_CMD:    begin ok = io_we;  ready = !gpu_cmd_full; end
            R_GPU_READ:   begin ok = !io_we; ready = !gpu_rb_empty; value = gpu_rb_data; end
            R_GPU_STATUS: begin ok = !io_we; value = {29'h0, gpu_rb_empty, gpu_cmd_full, gpu_idle}; end
            R_GPU_FLIPS:  begin ok = !io_we; value = gpu_flips; end
            R_BUTTONS:    begin ok = !io_we; value = {16'h0, buttons_q}; end
            R_FRAME:      begin ok = !io_we; value = frame; end
            R_FRAME_WAIT: begin ok = !io_we; ready = tick; value = frame + 32'd1; end
            R_SEED:       begin ok = !io_we; value = seed; end
            R_CYCLES:     begin ok = !io_we; value = cycles; end
            R_BAD_ACCESS: begin ok = !io_we; value = bad_access; end
            R_DEBUG_CHAR: ok = io_we;
            R_EXIT:       ok = io_we;
            default:      ok = 1'b0;
        endcase
    end

    // A bad access never waits.
    assign io_gnt = !ok || ready;

    assign cpu_wait_frame = waiting && !tick;
    assign frame_tick     = tick;
    assign cpu_wait_gpu   = io_req && ok && !ready && io_reg != R_FRAME_WAIT;

    logic accept, io_bad;
    assign accept = io_req && io_gnt;
    assign io_bad = accept && !ok;

    assign gpu_cmd_push = accept && ok && io_reg == R_GPU_CMD;
    assign gpu_cmd_data = io_wdata;
    assign gpu_rb_pop   = accept && ok && io_reg == R_GPU_READ;

    always_ff @(posedge clk) begin
        if (!rst_n) begin
            io_rdata    <= 32'h0;
            cycles      <= 32'h0;
            timer       <= 32'h0;
            frame       <= 32'h0;
            buttons_q   <= 16'h0;
            bad_access  <= 32'h0;
            debug_valid <= 1'b0;
            debug_char  <= 8'h0;
            exit_valid  <= 1'b0;
            exit_code   <= 32'h0;
        end else begin
            cycles      <= cycles + 32'd1;
            timer       <= tick || frame_fast ? 32'h0 : timer + 32'd1;
            if (tick) begin
                frame     <= frame + 32'd1;
                buttons_q <= buttons;
            end
            bad_access  <= bad_access + {31'h0, i_bad} + {31'h0, d_bad} + {31'h0, io_bad};
            debug_valid <= accept && ok && io_reg == R_DEBUG_CHAR;
            exit_valid  <= accept && ok && io_reg == R_EXIT;
            if (accept && ok && io_reg == R_DEBUG_CHAR) debug_char <= io_wdata[7:0];
            if (accept && ok && io_reg == R_EXIT) exit_code <= io_wdata;
            if (accept) io_rdata <= ok ? value : 32'h0;
        end
    end
endmodule
