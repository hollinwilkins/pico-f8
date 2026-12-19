module top(
    input  logic clk, reset, go, push,
    input  logic [31:0] push_data,
    output logic full, done
);
    logic empty, pop; logic [31:0] data;
    logic [15:0] a; logic en, we, rdone; logic [7:0] wd, rd;
    pf8_fifo #(.WIDTH(32), .DEPTH_LOG2(9)) fifo(
        .clk, .reset, .push, .push_data, .full, .pop, .pop_data(data), .empty);
    pf8_ram #(.WIDTH(8), .ADDR_BITS(16)) ram(
        .clk, .reset, .addr0(a), .content_en(en), .write_en(we), .write_data(wd),
        .read_data(rd), .done(rdone));
    main gpu(.cmd_valid(!empty), .cmd_data(data), .cmd_pop(pop),
             .vram_addr0(a), .vram_content_en(en), .vram_write_en(we),
             .vram_write_data(wd), .vram_read_data(rd), .vram_done(rdone),
             .go, .clk, .reset, .done);
endmodule
