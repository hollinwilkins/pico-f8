// R8 experiment 1: 1280x720 at 60 Hz video timing and a test pattern, for
// the DisplayPort controller's live input. Runs on the 74.25 MHz pixel clock.
//
// CEA-861 720p60 timing, in pixel clocks and lines:
//
//            active  front porch  sync  back porch  total
//   line      1280      110        40      220       1650
//   frame      720        5         5       20        750
//
// 1650 x 750 x 60 = 74.25 million pixels a second. Both syncs are active
// high in the standard; CONTROL can invert them, and de, for the experiment.
//
// The pattern: eight vertical colour bars, a one-pixel white frame around
// the edge of the picture (to see whether the first and last rows and
// columns arrive), and a 64x64 white square that moves one pixel a frame (to
// see that the picture is live).
//
// Pixel format on dp_live_video_in_pixel1[35:0], RGB 8 bits per colour
// (UG1085, "Live Video Format"): R in [35:28], G in [23:16], B in [11:4];
// the low four bits of each 12-bit field are zero.
module r8_video (
    input  logic        clk,          // 74.25 MHz
    input  logic        rst,          // high until the pixel clock is locked
    input  logic [31:0] control,      // r8_regs CONTROL, not yet synchronised
    output logic        hsync,
    output logic        vsync,
    output logic        de,
    output logic [35:0] pixel,
    output logic        frame_toggle
);
    localparam int H_ACTIVE = 1280, H_FP = 110, H_SYNC = 40, H_BP = 220;
    localparam int V_ACTIVE = 720,  V_FP = 5,   V_SYNC = 5,  V_BP = 20;
    localparam int H_TOTAL = H_ACTIVE + H_FP + H_SYNC + H_BP;   // 1650
    localparam int V_TOTAL = V_ACTIVE + V_FP + V_SYNC + V_BP;   // 750

    logic [10:0] x, y;            // position in the whole frame, blanking included
    logic [10:0] sq_x;            // left edge of the moving square
    logic [31:0] ctl_s1, ctl;     // CONTROL, synchronised (it changes rarely)

    always_ff @(posedge clk) begin
        ctl_s1 <= control;
        ctl    <= ctl_s1;
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            x <= 0; y <= 0; sq_x <= 0; frame_toggle <= 0;
        end else if (x == H_TOTAL - 1) begin
            x <= 0;
            if (y == V_TOTAL - 1) begin
                y <= 0;
                frame_toggle <= !frame_toggle;
                sq_x <= sq_x == H_ACTIVE - 64 ? 0 : sq_x + 1;
            end else begin
                y <= y + 1;
            end
        end else begin
            x <= x + 1;
        end
    end

    // What colour this pixel is (only meaningful while active).
    logic [23:0] rgb;
    logic        border, square;
    // PICO-8's first eight colours: black, dark blue, dark purple, dark green,
    // brown, dark grey, light grey, white.
    function automatic logic [23:0] bar(input logic [2:0] i);
        case (i)
            3'd0: return 24'h000000;  3'd1: return 24'h1D2B53;
            3'd2: return 24'h7E2553;  3'd3: return 24'h008751;
            3'd4: return 24'hAB5236;  3'd5: return 24'h5F574F;
            3'd6: return 24'hC2C3C7;  3'd7: return 24'hFFF1E8;
        endcase
    endfunction
    assign border = x == 0 || x == H_ACTIVE - 1 || y == 0 || y == V_ACTIVE - 1;
    assign square = x >= sq_x && x < sq_x + 64 && y >= 328 && y < 392;
    assign rgb    = border || square ? 24'hFFFFFF : bar(x / (H_ACTIVE / 8));

    // Outputs, registered.
    logic active, hs, vs;
    assign active = x < H_ACTIVE && y < V_ACTIVE;
    assign hs = x >= H_ACTIVE + H_FP && x < H_ACTIVE + H_FP + H_SYNC;
    assign vs = y >= V_ACTIVE + V_FP && y < V_ACTIVE + V_FP + V_SYNC;
    always_ff @(posedge clk) begin
        hsync <= hs ^ ctl[1];
        vsync <= vs ^ ctl[2];
        de    <= active ^ ctl[3];
        pixel <= active && ctl[0] ? {rgb[23:16], 4'h0, rgb[15:8], 4'h0, rgb[7:0], 4'h0} : 36'h0;
    end
endmodule
