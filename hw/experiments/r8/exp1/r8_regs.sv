// R8 experiment 1: a few registers the ARM side reads and writes over
// AXI4-Lite, through M_AXI_HPM0_FPD (base 0xA000_0000). Byte offsets:
//
//   0x00  ID       read   0x5046_3852 ("PF8R")
//   0x04  COUNT    read   counts pl_clk0 cycles: proves the PL is clocked
//   0x08  CONTROL  r/w    bit 0 pattern on (else black), bit 1 invert hsync,
//                         bit 2 invert vsync, bit 3 invert de
//   0x0C  STATUS   read   bit 0 pixel clock locked
//   0x10  FRAMES   read   frames the video timing has started (pixel clock
//                         domain, carried over as a toggle)
//   0x14  SCRATCH  r/w    any value
//
// AXI4-Lite in brief: a write is an address (AW) and data (W), each with
// valid/ready, answered on B; a read is an address (AR) answered on R. This
// slave takes one transaction at a time.
module r8_regs (
    input  logic        clk,
    input  logic        rst_n,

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

    output logic [31:0] control,
    input  logic        locked,
    input  logic        frame_toggle      // flips at every frame, pixel clock domain
);
    logic [31:0] count, frames, scratch;
    logic [2:0]  ft_sync;                 // the toggle, through two flip-flops, then one more to see it change
    logic        lock_s1, lock_s2;

    always_ff @(posedge clk) begin
        if (!rst_n) begin
            count <= 0; frames <= 0; ft_sync <= 0; lock_s1 <= 0; lock_s2 <= 0;
        end else begin
            count   <= count + 1;
            ft_sync <= {ft_sync[1:0], frame_toggle};
            if (ft_sync[2] != ft_sync[1]) frames <= frames + 1;
            lock_s1 <= locked;
            lock_s2 <= lock_s1;
        end
    end

    // Writes: take the address and data together, answer on B.
    assign awready = awvalid && wvalid && !bvalid;
    assign wready  = awready;
    assign bresp   = 2'b00;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            bvalid <= 0; control <= 0; scratch <= 0;
        end else begin
            if (bvalid && bready) bvalid <= 0;
            if (awready) begin
                bvalid <= 1;
                for (int i = 0; i < 4; i++)
                    if (wstrb[i]) case (awaddr[7:2])
                        6'h02: control[8*i +: 8] <= wdata[8*i +: 8];
                        6'h05: scratch[8*i +: 8] <= wdata[8*i +: 8];
                        default: ;
                    endcase
            end
        end
    end

    // Reads: answer on R the cycle after the address.
    assign arready = !rvalid;
    assign rresp   = 2'b00;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            rvalid <= 0; rdata <= 0;
        end else begin
            if (rvalid && rready) rvalid <= 0;
            if (arvalid && arready) begin
                rvalid <= 1;
                case (araddr[7:2])
                    6'h00: rdata <= 32'h5046_3852;
                    6'h01: rdata <= count;
                    6'h02: rdata <= control;
                    6'h03: rdata <= {31'b0, lock_s2};
                    6'h04: rdata <= frames;
                    6'h05: rdata <= scratch;
                    default: rdata <= 32'hDEAD_BEEF;
                endcase
            end
        end
    end
endmodule
