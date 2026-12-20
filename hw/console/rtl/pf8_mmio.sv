// The console's registers at 0x1000_0000 (docs/console-hardware.md,
// "Registers"; the table is in docs/planning/milestone3.md, section 4.3).
//
// Registers are whole 32-bit words; use 32-bit loads and stores (a byte
// store writes the whole register with whatever is on the other lanes).
// A read of a write-only register, a write to a read-only one, or any
// unused offset is a bad access: it is counted in BAD_ACCESS, a read
// returns 0, and a write does nothing.
//
// Requests come from pf8_bus. A request is accepted when io_req and io_gnt
// are both high; for a read, io_rdata holds the answer from the next cycle.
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

    // Set by the loader.
    input  logic [31:0] seed,

    // To the test bench (and, from M5, the PS).
    output logic        debug_valid,
    output logic [7:0]  debug_char,
    output logic        exit_valid,
    output logic [31:0] exit_code,
    output logic [31:0] bad_access
);
    // Register numbers: byte offset / 4.
    localparam logic [3:0] R_SEED       = 4'h7;   // 0x1C read
    localparam logic [3:0] R_CYCLES     = 4'h8;   // 0x20 read
    localparam logic [3:0] R_DEBUG_CHAR = 4'h9;   // 0x24 write
    localparam logic [3:0] R_EXIT       = 4'hA;   // 0x28 write
    localparam logic [3:0] R_BAD_ACCESS = 4'hB;   // 0x2C read

    logic [31:0] cycles;

    // Is this request a real register, and what does a read return?
    logic        ok;
    logic [31:0] value;
    always_comb begin
        ok    = 1'b0;
        value = 32'h0;
        case (io_reg)
            R_SEED:       begin ok = !io_we; value = seed;       end
            R_CYCLES:     begin ok = !io_we; value = cycles;     end
            R_BAD_ACCESS: begin ok = !io_we; value = bad_access; end
            R_DEBUG_CHAR: ok = io_we;
            R_EXIT:       ok = io_we;
            default:      ok = 1'b0;
        endcase
    end

    assign io_gnt = 1'b1;

    logic accept, io_bad;
    assign accept = io_req && io_gnt;
    assign io_bad = accept && !ok;

    always_ff @(posedge clk) begin
        if (!rst_n) begin
            io_rdata    <= 32'h0;
            cycles      <= 32'h0;
            bad_access  <= 32'h0;
            debug_valid <= 1'b0;
            debug_char  <= 8'h0;
            exit_valid  <= 1'b0;
            exit_code   <= 32'h0;
        end else begin
            cycles      <= cycles + 32'd1;
            bad_access  <= bad_access + {31'h0, i_bad} + {31'h0, d_bad} + {31'h0, io_bad};
            debug_valid <= accept && ok && io_reg == R_DEBUG_CHAR;
            exit_valid  <= accept && ok && io_reg == R_EXIT;
            if (accept && ok && io_reg == R_DEBUG_CHAR) debug_char <= io_wdata[7:0];
            if (accept && ok && io_reg == R_EXIT) exit_code <= io_wdata;
            if (accept) io_rdata <= ok ? value : 32'h0;
        end
    end
endmodule
