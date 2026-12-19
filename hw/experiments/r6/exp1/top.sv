module top(
    input  logic        clk, reset, go,
    input  logic        push,
    input  logic [31:0] push_data,
    output logic        full, done,
    output logic [31:0] sum,
    output logic        popped  // for counting
);
    logic empty, pop;
    logic [31:0] data;
    pf8_fifo #(.WIDTH(32), .DEPTH_LOG2(9)) fifo(
        .clk, .reset, .push, .push_data, .full, .pop, .pop_data(data), .empty);
    main gpu(.cmd_valid(!empty), .cmd_data(data), .cmd_pop(pop), .sum, .go, .clk, .reset, .done);
    assign popped = pop && !empty;
endmodule
