// The console without its GPU (milestone 5): CV32E40P, program RAM, the
// cart buffer, the bus and the registers, on one clock. The GPU's ports come
// out, so the board (hw/board/rtl/pf8_board_core.sv) can put its own GPU,
// with the two-clock display buffer, behind them; pf8_console.sv adds M2's
// single-clock GPU for the console's own bench and FPGA check.
// docs/console-hardware.md explains it; the design is in
// docs/planning/milestone3.md, section 4, and milestone5.md, section 4.
//
// Loading. Whatever loads the game (the test bench, or the PS on the board)
// uses the loader port while `run` is low. The core is then held in reset,
// and load_en writes load_data to the word load_addr of program RAM
// (load_cart low) or of the cart buffer (load_cart high). seed and
// boot_addr are read by the core from the moment run goes high, and must
// stay put after that.
//
// Reset. rst_n resets everything. In simulation it must start high and
// then fall: most of the core's flip-flops reset on the falling edge of
// their reset (research R7, section 4). The core's reset is rst_n && run,
// so keep run high until rst_n has fallen, then low until loading is done.
module pf8_console_core (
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

    // Frame timing (pf8_mmio.sv): fast mode for simulation, a tick every
    // frame_period cycles, or a tick at each video frame (the board).
    input  logic        frame_fast,
    input  logic [31:0] frame_period,
    input  logic        frame_video,
    input  logic        video_tick,
    input  logic        tick_allow,
    input  logic        tick_waiting,
    output logic [31:0] frame,
    output logic        frame_tick,     // high in the cycle of each tick

    // Buttons: player 0 in bits 7:0, player 1 in 15:8.
    input  logic [15:0] buttons,

    // The GPU (pf8_gpu.sv): a command word pushed while gpu_cmd_full is
    // low is taken; a read-back word is popped while gpu_rb_empty is low.
    output logic        gpu_cmd_push,
    output logic [31:0] gpu_cmd_data,
    input  logic        gpu_cmd_full,
    output logic        gpu_rb_pop,
    input  logic [31:0] gpu_rb_data,
    input  logic        gpu_rb_empty,
    input  logic        gpu_idle,
    input  logic [31:0] gpu_flips,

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
    // ---- the CPU ---------------------------------------------------------------------
    // RV32IMF. The FPU's three pipeline stages are spread through it by our
    // copy of cv32e40p_fp_wrapper.sv (PipeConfig DISTRIBUTED), which is what
    // lets it meet 100 MHz (research R7, section 10).
    logic        i_req, i_gnt, i_rvalid;
    logic [31:0] i_addr, i_rdata;
    logic        d_req, d_gnt, d_rvalid, d_we;
    logic [3:0]  d_be;
    logic [31:0] d_addr, d_wdata, d_rdata;

    cv32e40p_top #(
        .FPU(1), .FPU_ADDMUL_LAT(3), .FPU_OTHERS_LAT(3)
    ) cpu (
        .clk_i(clk), .rst_ni(rst_n && run),
        .pulp_clock_en_i(1'b1), .scan_cg_en_i(1'b0),
        .boot_addr_i(boot_addr), .mtvec_addr_i(32'h0), .dm_halt_addr_i(32'h0),
        .hart_id_i(32'h0), .dm_exception_addr_i(32'h0),
        .instr_req_o(i_req), .instr_gnt_i(i_gnt), .instr_rvalid_i(i_rvalid),
        .instr_addr_o(i_addr), .instr_rdata_i(i_rdata),
        .data_req_o(d_req), .data_gnt_i(d_gnt), .data_rvalid_i(d_rvalid), .data_we_o(d_we),
        .data_be_o(d_be), .data_addr_o(d_addr), .data_wdata_o(d_wdata), .data_rdata_i(d_rdata),
        .irq_i(32'h0), .irq_ack_o(), .irq_id_o(),
        .debug_req_i(1'b0), .debug_havereset_o(), .debug_running_o(), .debug_halted_o(),
        .fetch_enable_i(1'b1), .core_sleep_o());

    // ---- the bus -----------------------------------------------------------------------
    logic        ram_a_en, ram_b_en, cart_en, io_req, io_we, io_gnt, i_bad, d_bad;
    logic [3:0]  ram_b_we, io_reg;
    logic [14:0] ram_a_addr, ram_b_addr, cart_addr;
    logic [31:0] ram_a_rdata, ram_b_rdata, ram_b_wdata, cart_rdata, io_wdata, io_rdata;

    pf8_bus bus (
        .clk, .rst_n,
        .i_req, .i_addr, .i_gnt, .i_rvalid, .i_rdata,
        .d_req, .d_we, .d_be, .d_addr, .d_wdata, .d_gnt, .d_rvalid, .d_rdata,
        .ram_a_en, .ram_a_addr, .ram_a_rdata,
        .ram_b_en, .ram_b_we, .ram_b_addr, .ram_b_wdata, .ram_b_rdata,
        .cart_en, .cart_addr, .cart_rdata,
        .io_req, .io_we, .io_reg, .io_wdata, .io_gnt, .io_rdata,
        .i_bad, .d_bad);

    // ---- program RAM: port A instructions; port B data, or the loader ---------------
    logic loading;
    assign loading = !run;

    pf8_ram2p #(.ADDR_BITS(15)) ram (
        .clk,
        .a_en(ram_a_en), .a_we(4'b0), .a_addr(ram_a_addr), .a_wdata(32'h0), .a_rdata(ram_a_rdata),
        .b_en   (loading ? load_en && !load_cart : ram_b_en),
        .b_we   (loading ? 4'hF                  : ram_b_we),
        .b_addr (loading ? load_addr             : ram_b_addr),
        .b_wdata(loading ? load_data             : ram_b_wdata),
        .b_rdata(ram_b_rdata));

    // ---- cart buffer: port A the loader's, port B the core's reads ---------------------
    pf8_ram2p #(.ADDR_BITS(15)) cart (
        .clk,
        .a_en(loading && load_en && load_cart), .a_we(4'hF), .a_addr(load_addr),
        .a_wdata(load_data), .a_rdata(),
        .b_en(cart_en), .b_we(4'b0), .b_addr(cart_addr), .b_wdata(32'h0), .b_rdata(cart_rdata));

    // ---- registers --------------------------------------------------------------------
    pf8_mmio mmio (
        .clk, .rst_n,
        .io_req, .io_we, .io_reg, .io_wdata, .io_gnt, .io_rdata,
        .i_bad, .d_bad,
        .gpu_cmd_push, .gpu_cmd_data, .gpu_cmd_full,
        .gpu_rb_pop, .gpu_rb_data, .gpu_rb_empty, .gpu_idle, .gpu_flips,
        .frame_fast, .frame_period, .frame_video, .video_tick, .tick_allow, .tick_waiting, .frame, .frame_tick, .buttons, .seed,
        .debug_valid, .debug_char, .exit_valid, .exit_code, .bad_access,
        .cpu_wait_gpu, .cpu_wait_frame);

endmodule
