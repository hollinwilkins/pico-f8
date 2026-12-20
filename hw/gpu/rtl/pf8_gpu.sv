// The pico-f8 GPU: the Calyx core (generated from hw/gpu/core/gpu.py) wired
// to its command FIFO and its 64 KB of VRAM. The display buffer is outside
// it, because what reads it differs: pf8_gpu_single.sv adds M2's one-clock
// buffer (the GPU's own bench, the console), and the board uses the
// two-clock buffer scanout reads (hw/video/rtl/pf8_dispbuf.sv).
// docs/gpu-hardware.md explains each part.
module pf8_gpu (
    input  logic        clk,
    input  logic        reset,

    // Command words from the CPU (or the test bench).
    input  logic        cmd_push,
    input  logic [31:0] cmd_data,
    output logic        cmd_full,
    output logic [9:0]  cmd_count,  // words waiting in the command FIFO (0-512)

    // VRAM_READ results, for the CPU to read.
    input  logic        rb_pop,
    output logic [31:0] rb_data,
    output logic        rb_empty,

    // Status.
    output logic        idle,      // every command given so far is finished
    output logic [31:0] flips,     // frames finished
    output logic [31:0] errors,    // malformed commands skipped

    // The display buffer: FLIP writes the screen here, one byte a cycle
    // at most, then sets disp_pal and adds one to flips in the same cycle.
    output logic        disp_we,
    output logic [12:0] disp_addr,
    output logic [7:0]  disp_wdata,
    output logic [63:0] disp_pal     // the palette of the frame FLIP wrote last
);
    // ---- command FIFO --------------------------------------------------------
    logic        cmd_empty, cmd_pop;
    logic [31:0] cmd_word;
    pf8_fifo #(.WIDTH(32), .DEPTH_LOG2(9)) cmd_fifo (
        .clk, .reset,
        .push(cmd_push), .push_data(cmd_data), .full(cmd_full),
        .pop(cmd_pop), .pop_data(cmd_word), .empty(cmd_empty), .count(cmd_count));

    // ---- read-back FIFO: VRAM_READ's words wait here for the CPU -------------
    // 1 024 words: one VRAM_READ of up to 4 KB fits without the GPU waiting.
    logic        rb_push;
    logic        rb_full /*verilator public_flat_rd*/;  // the test bench counts cycles it is high
    logic [31:0] rb_word;
    pf8_fifo #(.WIDTH(32), .DEPTH_LOG2(10)) rb_fifo (
        .clk, .reset,
        .push(rb_push), .push_data(rb_word), .full(rb_full),
        .pop(rb_pop), .pop_data(rb_data), .empty(rb_empty), .count());

    // ---- VRAM: 64 KB, one byte per address ---------------------------------------
    logic [15:0] vram_addr;
    logic        vram_en, vram_we, vram_done;
    logic [7:0]  vram_wdata, vram_rdata;
    pf8_ram #(.WIDTH(8), .ADDR_BITS(16)) vram (
        .clk, .reset,
        .addr0(vram_addr), .content_en(vram_en), .write_en(vram_we),
        .write_data(vram_wdata), .read_data(vram_rdata), .done(vram_done));

    // ---- the display buffer's port -----------------------------------------------
    // The core only writes the display buffer, so its read data is never
    // used. done follows content_en a cycle later, as pf8_ram's does.
    logic disp_en, disp_wr, disp_done;
    always_ff @(posedge clk)
        if (reset) disp_done <= 1'b0;
        else       disp_done <= disp_en;
    assign disp_we = disp_en && disp_wr;

    // ---- the Calyx core ---------------------------------------------------------------
    // It starts when reset ends and never finishes (go stays high).
    logic core_idle;
    main core (
        .clk, .reset, .go(!reset), .done(),
        .cmd_valid(!cmd_empty), .cmd_data(cmd_word), .cmd_pop(cmd_pop),
        .rb_full, .rb_push, .rb_word,
        .idle(core_idle), .flips, .errors, .disp_pal,
        .vram_addr0(vram_addr), .vram_content_en(vram_en), .vram_write_en(vram_we),
        .vram_write_data(vram_wdata), .vram_read_data(vram_rdata), .vram_done(vram_done),
        .disp_addr0(disp_addr), .disp_content_en(disp_en), .disp_write_en(disp_wr),
        .disp_write_data(disp_wdata), .disp_read_data(8'h00), .disp_done(disp_done));

    // The core reports idle only while it waits for a header with the FIFO
    // empty, so nothing is left to do.
    assign idle = core_idle && cmd_empty;
endmodule
