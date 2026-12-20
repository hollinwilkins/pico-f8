// The display buffer between two clocks (milestone 4): the GPU writes
// finished frames on its 100 MHz clock, and scanout reads them on the
// 74.25 MHz pixel clock. docs/video-hardware.md explains it.
//
// Two banks of 8 KB. The GPU always writes the back bank; scanout reads the
// front bank. Once a frame, when scanout has finished the picture
// (frame_end), the two swap if the GPU has finished a FLIP since the last
// swap. If the GPU is in the middle of a FLIP's copy just then, the swap
// waits for the copy to end: a copy takes about 0.25 ms, and the blank
// lines before the next picture last 2.4 ms. So scanout never shows a frame
// that is half written (no tearing), and a finished frame is never kept
// off the screen by a copy that happens to cross the end of the picture.
//
// The swap is a handshake across the clocks:
//   1. frame_end (pixel clock) flips req, a toggle.
//   2. The GPU side sees the change, two flip-flops later. Once no copy is
//      under way, if a finished frame is waiting, it swaps the banks, keeps
//      that frame's palette and flip number; either way it then flips ack.
//   3. The pixel side sees ack change, two flip-flops later, and takes the
//      new front bank and palette. Both have been steady since before ack
//      changed, so they are safe to read across the clocks.
// It all happens in the lines below the picture, long before the next
// picture starts.
module pf8_dispbuf (
    // The GPU's side.
    input  logic        clk,
    input  logic        reset,
    input  logic        we,
    input  logic [12:0] waddr,
    input  logic [7:0]  wdata,
    input  logic [31:0] flips,      // the GPU's frame count: FLIP adds one when done
    input  logic [63:0] pal,        // the palette of the last frame FLIP wrote
    output logic [31:0] shown,      // the flip number of the frame on screen
    output logic [31:0] frames,     // video frames finished (frame_end), counted here

    // Scanout's side.
    input  logic        pclk,
    input  logic        preset,
    input  logic [12:0] raddr,
    output logic [7:0]  rdata,      // one pixel clock after raddr
    output logic [63:0] ppal,       // the front bank's palette
    input  logic        frame_end   // one pulse when the picture has been read
);
    // ---- the RAM: 16 KB, written on clk, read on pclk --------------------------
    // One bit of the address picks the bank. Vivado makes this a block RAM
    // with a port on each clock.
    logic [7:0] mem[16384] /*verilator public_flat_rw*/;
    logic       front;      // GPU side: the bank scanout shows
    logic       pfront;     // pixel side: the same, as scanout last learnt it
    always_ff @(posedge clk)
        if (we) mem[{!front, waddr}] <= wdata;
    always_ff @(posedge pclk)
        rdata <= mem[{pfront, raddr}];

    // ---- GPU side ---------------------------------------------------------------
    logic [2:0]  req_s;         // req, synchronised; [2] is the previous value
    logic        ack;
    logic        copying;       // the GPU has written since its last FLIP finished
    logic [31:0] last_flips;
    logic [63:0] front_pal;
    logic        waiting;       // req seen, ack not yet given
    logic        req;           // pixel side, below
    wire         req_seen = req_s[2] != req_s[1];
    // A copy is under way from the GPU's first write until flips changes.
    // In the cycle flips changes the copy is over and pal is already the new
    // frame's (FLIP sets both together), so a swap may happen then.
    wire         busy = we || (copying && flips == last_flips);

    always_ff @(posedge clk) begin
        if (reset) begin
            req_s <= '0; ack <= 1'b0; waiting <= 1'b0; copying <= 1'b0; last_flips <= '0;
            front <= 1'b0; front_pal <= '0; shown <= '0; frames <= '0;
        end else begin
            req_s <= {req_s[1:0], req};
            last_flips <= flips;
            // A write starts a copy; FLIP finishing (flips changing) ends it.
            if (we) copying <= 1'b1;
            else if (flips != last_flips) copying <= 1'b0;
            if (req_seen) frames <= frames + 1;
            if (req_seen) waiting <= 1'b1;
            if ((req_seen || waiting) && !busy) begin
                if (flips != shown) begin
                    front <= !front;
                    front_pal <= pal;
                    shown <= flips;
                end
                ack <= !ack;
                waiting <= 1'b0;
            end
        end
    end

    // ---- pixel side -------------------------------------------------------------
    logic [2:0] ack_s;
    always_ff @(posedge pclk) begin
        if (preset) begin
            req <= 1'b0; ack_s <= '0; pfront <= 1'b0; ppal <= '0;
        end else begin
            if (frame_end) req <= !req;
            ack_s <= {ack_s[1:0], ack};
            if (ack_s[2] != ack_s[1]) begin
                pfront <= front;
                ppal <= front_pal;
            end
        end
    end
endmodule
