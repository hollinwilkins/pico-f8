// The console's bus: takes requests from CV32E40P's two ports and sends each
// to program RAM, the cart buffer or the registers, by address
// (docs/console-hardware.md, "The bus").
//
// Both of the core's ports speak OBI: the core raises req with an address;
// a request is accepted at a clock edge where req and gnt are both high; one
// cycle later rvalid is high, with rdata for a read. Every block here
// answers exactly one cycle after accepting, so the bus only needs to
// remember, for each port, which block it gave the last request to.
//
// Memory map:
//   0x0000_0000  program RAM, 128 KB   fetch, read, write
//   0x1000_0000  registers, 64 bytes   read, write (pf8_mmio)
//   0x2000_0000  cart buffer, 128 KB   read
// Anything else is a bad access: the request is accepted, a read returns
// 0, a write does nothing, and i_bad or d_bad is high for that cycle.
module pf8_bus (
    input  logic        clk,
    input  logic        rst_n,

    // CV32E40P's instruction port.
    input  logic        i_req,
    input  logic [31:0] i_addr,
    output logic        i_gnt,
    output logic        i_rvalid,
    output logic [31:0] i_rdata,

    // CV32E40P's data port.
    input  logic        d_req,
    input  logic        d_we,
    input  logic [3:0]  d_be,
    input  logic [31:0] d_addr,
    input  logic [31:0] d_wdata,
    output logic        d_gnt,
    output logic        d_rvalid,
    output logic [31:0] d_rdata,

    // Program RAM: port A for instructions, port B for data.
    output logic        ram_a_en,
    output logic [14:0] ram_a_addr,
    input  logic [31:0] ram_a_rdata,
    output logic        ram_b_en,
    output logic [3:0]  ram_b_we,
    output logic [14:0] ram_b_addr,
    output logic [31:0] ram_b_wdata,
    input  logic [31:0] ram_b_rdata,

    // Cart buffer, read-only for the core.
    output logic        cart_en,
    output logic [14:0] cart_addr,
    input  logic [31:0] cart_rdata,

    // Registers. io_gnt may stay low: then the core waits.
    output logic        io_req,
    output logic        io_we,
    output logic [3:0]  io_reg,       // register number: offset / 4
    output logic [31:0] io_wdata,
    input  logic        io_gnt,
    input  logic [31:0] io_rdata,

    // A bad access was accepted this cycle, on each port.
    output logic        i_bad,
    output logic        d_bad
);
    // ---- instruction port: program RAM only ---------------------------------
    logic i_ram;
    assign i_ram      = i_addr[31:17] == 15'h0;
    assign i_gnt      = 1'b1;
    assign ram_a_en   = i_req && i_ram;
    assign ram_a_addr = i_addr[16:2];
    assign i_bad      = i_req && !i_ram;

    logic i_was_ram;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            i_rvalid  <= 1'b0;
            i_was_ram <= 1'b0;
        end else begin
            i_rvalid  <= i_req;          // i_gnt is always high
            i_was_ram <= i_ram;
        end
    end
    assign i_rdata = i_was_ram ? ram_a_rdata : 32'h0;

    // ---- data port ---------------------------------------------------------------
    logic d_ram, d_io, d_cart, d_ok;
    assign d_ram  = d_addr[31:17] == 15'h0000;               // 0x0000_0000 - 0x0001_FFFF
    assign d_io   = d_addr[31:6]  == 26'h040_0000;           // 0x1000_0000 - 0x1000_003F
    assign d_cart = d_addr[31:17] == 15'h1000 && !d_we;      // 0x2000_0000 - 0x2001_FFFF, reads
    assign d_ok   = d_ram || d_io || d_cart;

    assign d_gnt = d_io ? io_gnt : 1'b1;
    assign d_bad = d_req && !d_ok;

    assign ram_b_en    = d_req && d_ram;
    assign ram_b_we    = d_we ? d_be : 4'b0;
    assign ram_b_addr  = d_addr[16:2];
    assign ram_b_wdata = d_wdata;

    assign cart_en   = d_req && d_cart;
    assign cart_addr = d_addr[16:2];

    assign io_req   = d_req && d_io;
    assign io_we    = d_we;
    assign io_reg   = d_addr[5:2];
    assign io_wdata = d_wdata;

    // Which block answers next cycle.
    typedef enum logic [1:0] { FROM_NONE, FROM_RAM, FROM_CART, FROM_IO } source_t;
    source_t d_from;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            d_rvalid <= 1'b0;
            d_from   <= FROM_NONE;
        end else begin
            d_rvalid <= d_req && d_gnt;
            d_from   <= d_ram ? FROM_RAM : d_cart ? FROM_CART : d_io ? FROM_IO : FROM_NONE;
        end
    end
    always_comb begin
        case (d_from)
            FROM_RAM:  d_rdata = ram_b_rdata;
            FROM_CART: d_rdata = cart_rdata;
            FROM_IO:   d_rdata = io_rdata;
            default:   d_rdata = 32'h0;
        endcase
    end
endmodule
