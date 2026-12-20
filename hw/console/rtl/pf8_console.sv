// The pico-f8 console as M3 built it: the console core (pf8_console_core.sv:
// CV32E40P, program RAM, the cart buffer, the bus and the registers) with
// M2's GPU and its single-clock display buffer, all on one clock. The
// console's bench and FPGA check use this; the board puts the core with its
// own GPU instead (hw/board/rtl/pf8_board_core.sv). docs/console-hardware.md
// explains it; the design is in docs/planning/milestone3.md, section 4.
//
// Loading and reset are the core's: see pf8_console_core.sv.
module pf8_console (
    input  logic        clk,
    input  logic        rst_n,

    // Loader port.
    input  logic        run,
    input  logic        load_en,
    input  logic        load_cart,
    input  logic [14:0] load_addr,      // word address
    input  logic [31:0] load_data,
    input  logic [31:0] seed,
    input  logic [31:0] boot_addr,

    // Frame timing (pf8_mmio.sv): fast mode for simulation, or a tick every
    // frame_period cycles. The FPGA check ties these to timed mode at 60 per
    // second.
    input  logic        frame_fast,
    input  logic [31:0] frame_period,
    output logic [31:0] frame,

    // Buttons: player 0 in bits 7:0, player 1 in 15:8.
    input  logic [15:0] buttons,

    // The GPU, as the test bench watches it: each word it takes from the CPU,
    // each read-back word the CPU takes, and its status. disp_pal is the
    // finished frame's palette.
    output logic        gpu_cmd_push,
    output logic [31:0] gpu_cmd_data,
    output logic        gpu_rb_pop,
    output logic [31:0] gpu_rb_data,
    output logic        gpu_idle,
    output logic [31:0] gpu_flips,
    output logic [31:0] gpu_errors,
    output logic [63:0] disp_pal,

    // Debug text, test exit and bad-access count (registers 0x24, 0x28, 0x2C).
    output logic        debug_valid,
    output logic [7:0]  debug_char,
    output logic        exit_valid,
    output logic [31:0] exit_code,
    output logic [31:0] bad_access,

    // For measuring (pf8_mmio.sv): the core is waiting for the GPU's
    // registers, or for the frame tick.
    output logic        cpu_wait_gpu,
    output logic        cpu_wait_frame
);
    logic gpu_cmd_full, gpu_rb_empty;

    pf8_console_core core (
        .clk, .rst_n,
        .run, .load_en, .load_cart, .load_addr, .load_data, .seed, .boot_addr,
        .frame_fast, .frame_period, .frame_video(1'b0), .video_tick(1'b0), .tick_allow(1'b1), .tick_waiting(1'b0), .frame, .frame_tick(),
        .buttons,
        .gpu_cmd_push, .gpu_cmd_data, .gpu_cmd_full, .gpu_rb_pop, .gpu_rb_data, .gpu_rb_empty,
        .gpu_idle, .gpu_flips,
        .debug_valid, .debug_char, .exit_valid, .exit_code, .bad_access,
        .cpu_wait_gpu, .cpu_wait_frame);

    // ---- the GPU, with its one-clock display buffer, as in M2 ---------------------------
    pf8_gpu_single gpu (
        .clk, .reset(!rst_n),
        .cmd_push(gpu_cmd_push), .cmd_data(gpu_cmd_data), .cmd_full(gpu_cmd_full),
        .rb_pop(gpu_rb_pop), .rb_data(gpu_rb_data), .rb_empty(gpu_rb_empty),
        .idle(gpu_idle), .flips(gpu_flips), .errors(gpu_errors), .disp_pal);
endmodule
