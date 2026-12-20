// Scanout (milestone 4): turns the display buffer into 1280x720 video at
// 60 Hz for the DisplayPort controller's live input. Runs on the 74.25 MHz
// pixel clock. docs/video-hardware.md explains it.
//
// Timing is CEA-861 720p60, in pixel clocks and lines:
//
//            active  front porch  sync  back porch  total
//   line      1280      110        40      220       1650
//   frame      720        5         5       20        750
//
// Both syncs are active high. The 128x128 picture is shown with each pixel
// 5x5, centred: x 320-959, y 40-679. Everything else is black.
//
// Pixels leave as RGB, 8 bits a colour, on pixel[35:0]: R in [35:28],
// G in [23:16], B in [11:4] (UG1085, "Live Video Format").
module pf8_scanout (
    input  logic        clk,          // 74.25 MHz
    input  logic        reset,        // high until the pixel clock is steady
    input  logic        video_on,     // from a register on another clock; 0: black
    // The display buffer (pf8_dispbuf): one byte holds two pixels, left in
    // the low four bits; 64 bytes a row.
    output logic [12:0] raddr,
    input  logic [7:0]  rdata,        // the byte at raddr, one clock later
    input  logic [63:0] pal,          // the frame's display palette, 16 x 4 bits
    output logic        frame_end,    // one pulse when the picture has been read
    // To the DisplayPort controller.
    output logic        hsync,
    output logic        vsync,
    output logic        de,
    output logic [35:0] pixel
);
    localparam int H_ACTIVE = 1280, H_FP = 110, H_SYNC = 40, H_BP = 220;
    localparam int V_ACTIVE = 720,  V_FP = 5,   V_SYNC = 5,  V_BP = 20;
    localparam int H_TOTAL = H_ACTIVE + H_FP + H_SYNC + H_BP;   // 1650
    localparam int V_TOTAL = V_ACTIVE + V_FP + V_SYNC + V_BP;   // 750
    localparam int SCALE = 5;
    localparam int PIC_X0 = (H_ACTIVE - 128 * SCALE) / 2;       // 320
    localparam int PIC_Y0 = (V_ACTIVE - 128 * SCALE) / 2;       // 40

    // ---- stage 0: where we are -------------------------------------------------
    // x, y: position in the whole frame, blanking included. sub_x counts 0-4
    // along the picture and steps col each time it wraps; sub_y and row do
    // the same down it. So no division is needed to find the GPU pixel.
    logic [10:0] x, y;
    logic [2:0]  sub_x, sub_y;
    logic [6:0]  col, row;
    logic        in_x, in_y;
    assign in_x = x >= PIC_X0 && x < PIC_X0 + 128 * SCALE;
    assign in_y = y >= PIC_Y0 && y < PIC_Y0 + 128 * SCALE;

    always_ff @(posedge clk) begin
        if (reset) begin
            x <= '0; y <= '0; sub_x <= '0; col <= '0; sub_y <= '0; row <= '0;
        end else begin
            // Along the line: the counters describe the next pixel.
            if (!in_x)              begin sub_x <= '0; col <= '0; end
            else if (sub_x == SCALE - 1) begin sub_x <= '0; col <= col + 1; end
            else                         sub_x <= sub_x + 1;
            if (x == H_TOTAL - 1) begin
                x <= '0;
                y <= y == V_TOTAL - 1 ? '0 : y + 1;
                // Down the frame, stepped at the end of each line.
                if (!in_y)              begin sub_y <= '0; row <= '0; end
                else if (sub_y == SCALE - 1) begin sub_y <= '0; row <= row + 1; end
                else                         sub_y <= sub_y + 1;
            end else begin
                x <= x + 1;
            end
        end
    end

    assign raddr = {row, col[6:1]};                 // row x 64 + col / 2
    assign frame_end = !reset && x == 0 && y == PIC_Y0 + 128 * SCALE;

    logic active, hs, vs;
    assign active = x < H_ACTIVE && y < V_ACTIVE;
    assign hs = x >= H_ACTIVE + H_FP && x < H_ACTIVE + H_FP + H_SYNC;
    assign vs = y >= V_ACTIVE + V_FP && y < V_ACTIVE + V_FP + V_SYNC;

    // video_on comes from another clock and changes rarely: two flip-flops.
    logic on_s1, on;
    always_ff @(posedge clk) begin
        on_s1 <= video_on;
        on    <= on_s1;
    end

    // ---- stage 1: the display buffer answers -----------------------------------
    // Everything that goes with this pixel waits a clock with it.
    logic       nib1, pic1, hs1, vs1, de1;
    always_ff @(posedge clk) begin
        nib1 <= col[0];
        pic1 <= in_x && in_y;
        hs1 <= hs; vs1 <= vs; de1 <= active;
    end

    // ---- stage 2: colour index through the display palette ----------------------
    logic [3:0] idx, colour2;
    logic       pic2, hs2, vs2, de2;
    assign idx = nib1 ? rdata[7:4] : rdata[3:0];
    always_ff @(posedge clk) begin
        colour2 <= pal[4 * idx +: 4];
        pic2 <= pic1; hs2 <= hs1; vs2 <= vs1; de2 <= de1;
    end

    // ---- stage 3: PICO-8's 16 colours, and out ----------------------------------
    // The same colours as refmodel/pf8_palette.h; the test bench checks every
    // pixel against that file.
    function automatic logic [23:0] rgb(input logic [3:0] c);
        case (c)
            4'd0:  return 24'h000000;  4'd1:  return 24'h1D2B53;
            4'd2:  return 24'h7E2553;  4'd3:  return 24'h008751;
            4'd4:  return 24'hAB5236;  4'd5:  return 24'h5F574F;
            4'd6:  return 24'hC2C3C7;  4'd7:  return 24'hFFF1E8;
            4'd8:  return 24'hFF004D;  4'd9:  return 24'hFFA300;
            4'd10: return 24'hFFEC27;  4'd11: return 24'h00E756;
            4'd12: return 24'h29ADFF;  4'd13: return 24'h83769C;
            4'd14: return 24'hFF77A8;  4'd15: return 24'hFFCCAA;
        endcase
    endfunction
    logic [23:0] c24;
    assign c24 = pic2 && on ? rgb(colour2) : 24'h000000;
    always_ff @(posedge clk) begin
        hsync <= hs2;
        vsync <= vs2;
        de    <= de2;
        pixel <= {c24[23:16], 4'h0, c24[15:8], 4'h0, c24[7:0], 4'h0};
    end
endmodule
