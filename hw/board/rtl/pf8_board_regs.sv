// The registers the ARM side (PS) uses to drive the board design
// (milestone 4), on AXI4-Lite through M_AXI_HPM0_FPD at 0xA000_0000. All on
// the 100 MHz clock. docs/video-hardware.md explains them. Byte offsets:
//
//   0x00  ID            read   0x5046_3842 ("PF8B")
//   0x04  CYCLES        read   100 MHz clock cycles, low 32 bits
//   0x08  CONTROL       r/w    bit 0 video on; bit 1 hold the GPU in reset
//   0x0C  STATUS        read   bit 0 pixel clock locked; bit 1 GPU idle;
//                              bit 2 a read-back word is waiting
//   0x10  VIDEO_FRAMES  read   pictures scanout has finished
//   0x14  GPU_FLIPS     read   frames the GPU has finished
//   0x18  GPU_SHOWN     read   the GPU_FLIPS number of the frame on screen
//   0x1C  GPU_ERRORS    read   malformed commands the GPU skipped
//   0x20  GPU_FREE      read   room in the command FIFO, in words (0-512)
//   0x24  GPU_CMD       write  push one command word
//   0x28  GPU_DROPPED   read   words written to GPU_CMD while the FIFO was full
//   0x2C  GPU_RB        read   take one VRAM_READ word (0 if none is waiting)
//   other               read   0xDEAD_BEEF; writes are ignored
//
// The PS never waits on the bus: a word written to a full FIFO is dropped
// and counted, so a stopped GPU can never freeze Linux. The player reads
// GPU_FREE and writes at most that many words.
//
// AXI4-Lite in brief: a write is an address (AW) and data (W), each with
// valid/ready, answered on B; a read is an address (AR) answered on R. This
// slave takes one transaction at a time, as R8's did.
module pf8_board_regs (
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
    input  logic        locked,        // pixel clock locked: from the MMCM, not synchronised
    // The GPU and the display buffer.
    output logic        cmd_push,
    output logic [31:0] cmd_data,
    input  logic        cmd_full,
    input  logic [9:0]  cmd_count,
    output logic        rb_pop,
    input  logic [31:0] rb_data,
    input  logic        rb_empty,
    input  logic        idle,
    input  logic [31:0] flips,
    input  logic [31:0] errors,
    input  logic [31:0] shown,
    input  logic [31:0] frames
);
    logic [31:0] cycles, dropped;
    logic        lock_s1, lock_s2;

    always_ff @(posedge clk) begin
        if (!rst_n) begin
            cycles <= '0; lock_s1 <= 1'b0; lock_s2 <= 1'b0;
        end else begin
            cycles  <= cycles + 1;
            lock_s1 <= locked;
            lock_s2 <= lock_s1;
        end
    end

    // ---- writes: take the address and data together, answer on B -------------
    assign awready = awvalid && wvalid && !bvalid;
    assign wready  = awready;
    assign bresp   = 2'b00;
    wire   cmd_write = awready && awaddr[7:2] == 6'h09 && wstrb == 4'hF;
    assign cmd_push = cmd_write && !cmd_full;
    assign cmd_data = wdata;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            bvalid <= 1'b0; control <= '0; dropped <= '0;
        end else begin
            if (bvalid && bready) bvalid <= 1'b0;
            if (awready) begin
                bvalid <= 1'b1;
                if (awaddr[7:2] == 6'h02)
                    for (int i = 0; i < 4; i++)
                        if (wstrb[i]) control[8*i +: 8] <= wdata[8*i +: 8];
                if (cmd_write && cmd_full) dropped <= dropped + 1;
            end
        end
    end

    // ---- reads: answer on R the cycle after the address ------------------------
    // Reading GPU_RB takes the word it returns (first-word fall-through: the
    // oldest word is already on rb_data).
    assign arready = !rvalid;
    assign rresp   = 2'b00;
    wire   rd_now = arvalid && arready;
    assign rb_pop = rd_now && araddr[7:2] == 6'h0B && !rb_empty;
    always_ff @(posedge clk) begin
        if (!rst_n) begin
            rvalid <= 1'b0; rdata <= '0;
        end else begin
            if (rvalid && rready) rvalid <= 1'b0;
            if (rd_now) begin
                rvalid <= 1'b1;
                case (araddr[7:2])
                    6'h00: rdata <= 32'h5046_3842;
                    6'h01: rdata <= cycles;
                    6'h02: rdata <= control;
                    6'h03: rdata <= {29'b0, !rb_empty, idle, lock_s2};
                    6'h04: rdata <= frames;
                    6'h05: rdata <= flips;
                    6'h06: rdata <= shown;
                    6'h07: rdata <= errors;
                    6'h08: rdata <= 32'd512 - {22'b0, cmd_count};
                    6'h0A: rdata <= dropped;
                    6'h0B: rdata <= rb_empty ? 32'h0 : rb_data;
                    default: rdata <= 32'hDEAD_BEEF;
                endcase
            end
        end
    end
endmodule
