// The pico-f8 GPU: the Calyx core (generated from hw/gpu/core/gpu.py) wired
// to its command FIFO, its 64 KB of VRAM and the display buffer.
// docs/gpu-hardware.md explains each part.
module pf8_gpu (
    input  logic        clk,
    input  logic        reset,

    // Command words from the CPU (or the test bench).
    input  logic        cmd_push,
    input  logic [31:0] cmd_data,
    output logic        cmd_full,

    // Status.
    output logic        idle,      // every command given so far is finished
    output logic [31:0] flips,     // frames finished
    output logic [31:0] errors,    // malformed commands skipped

    // The finished frame's palette, for scanout (M4).
    output logic [63:0] disp_pal
);
    // ---- command FIFO --------------------------------------------------------
    logic        cmd_empty, cmd_pop;
    logic [31:0] cmd_word;
    pf8_fifo #(.WIDTH(32), .DEPTH_LOG2(9)) cmd_fifo (
        .clk, .reset,
        .push(cmd_push), .push_data(cmd_data), .full(cmd_full),
        .pop(cmd_pop), .pop_data(cmd_word), .empty(cmd_empty));

    // ---- VRAM: 64 KB, one byte per address ---------------------------------------
    logic [15:0] vram_addr;
    logic        vram_en, vram_we, vram_done;
    logic [7:0]  vram_wdata, vram_rdata;
    pf8_ram #(.WIDTH(8), .ADDR_BITS(16)) vram (
        .clk, .reset,
        .addr0(vram_addr), .content_en(vram_en), .write_en(vram_we),
        .write_data(vram_wdata), .read_data(vram_rdata), .done(vram_done));

    // ---- display buffer: the last finished frame, 8 KB ----------------------------
    // One port for now; scanout gets a second port on the video clock in M4.
    logic [12:0] disp_addr;
    logic        disp_en, disp_we, disp_done;
    logic [7:0]  disp_wdata, disp_rdata;
    pf8_ram #(.WIDTH(8), .ADDR_BITS(13)) display (
        .clk, .reset,
        .addr0(disp_addr), .content_en(disp_en), .write_en(disp_we),
        .write_data(disp_wdata), .read_data(disp_rdata), .done(disp_done));

    // ---- the Calyx core ---------------------------------------------------------------
    // It starts when reset ends and never finishes (go stays high).
    logic core_idle;
    main core (
        .clk, .reset, .go(!reset), .done(),
        .cmd_valid(!cmd_empty), .cmd_data(cmd_word), .cmd_pop(cmd_pop),
        .idle(core_idle), .flips, .errors, .disp_pal,
        .vram_addr0(vram_addr), .vram_content_en(vram_en), .vram_write_en(vram_we),
        .vram_write_data(vram_wdata), .vram_read_data(vram_rdata), .vram_done(vram_done),
        .disp_addr0(disp_addr), .disp_content_en(disp_en), .disp_write_en(disp_we),
        .disp_write_data(disp_wdata), .disp_read_data(disp_rdata), .disp_done(disp_done));

    // The core reports idle only while it waits for a header with the FIFO
    // empty, so nothing is left to do.
    assign idle = core_idle && cmd_empty;
endmodule
