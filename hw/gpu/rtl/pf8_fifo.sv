// Single-clock FIFO with first-word fall-through: when not empty, the
// oldest word is already on pop_data; pop removes it at the next clock edge.
module pf8_fifo #(
    parameter int WIDTH = 32,
    parameter int DEPTH_LOG2 = 9
) (
    input  logic             clk,
    input  logic             reset,
    input  logic             push,
    input  logic [WIDTH-1:0] push_data,
    output logic             full,
    input  logic             pop,
    output logic [WIDTH-1:0] pop_data,
    output logic             empty,
    output logic [DEPTH_LOG2:0] count   // words held, 0 to 2**DEPTH_LOG2
);
    logic [WIDTH-1:0] mem[2**DEPTH_LOG2];
    logic [DEPTH_LOG2:0] wr, rd;  // one extra bit tells full from empty

    assign empty = wr == rd;
    assign full = wr == {~rd[DEPTH_LOG2], rd[DEPTH_LOG2-1:0]};
    assign pop_data = mem[rd[DEPTH_LOG2-1:0]];
    assign count = wr - rd;

    always_ff @(posedge clk) begin
        if (reset) begin
            wr <= '0;
            rd <= '0;
        end else begin
            if (push && !full) begin
                mem[wr[DEPTH_LOG2-1:0]] <= push_data;
                wr <= wr + 1'b1;
            end
            if (pop && !empty) rd <= rd + 1'b1;
        end
    end
endmodule
