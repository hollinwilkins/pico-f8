module top(
    input  logic clk, reset, go,
    input  logic [7:0] x0, y0, x1, y1, sx, sy,
    input  logic [3:0] col,
    output logic done
);
    logic [15:0] a; logic en, we, rdone; logic [7:0] wd, rd;
    pf8_ram #(.WIDTH(8), .ADDR_BITS(16)) ram(
        .clk, .reset, .addr0(a), .content_en(en), .write_en(we), .write_data(wd),
        .read_data(rd), .done(rdone));
    main gpu(.x0, .y0, .x1, .y1, .sx, .sy, .col,
             .vram_addr0(a), .vram_content_en(en), .vram_write_en(we),
             .vram_write_data(wd), .vram_read_data(rd), .vram_done(rdone),
             .go, .clk, .reset, .done);
endmodule
