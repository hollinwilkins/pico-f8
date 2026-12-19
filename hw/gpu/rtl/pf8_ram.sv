// Single-port RAM with the same ports and timing as Calyx's seq_mem_d1:
// content_en starts a read or write; read_data and done arrive one cycle
// later. read_data holds its value until the next access.
module pf8_ram #(
    parameter int WIDTH = 8,
    parameter int ADDR_BITS = 16
) (
    input  logic                 clk,
    input  logic                 reset,
    input  logic [ADDR_BITS-1:0] addr0,
    input  logic                 content_en,
    input  logic                 write_en,
    input  logic [WIDTH-1:0]     write_data,
    output logic [WIDTH-1:0]     read_data,
    output logic                 done
);
    logic [WIDTH-1:0] mem[2**ADDR_BITS] /*verilator public_flat_rw*/;
    always_ff @(posedge clk) begin
        if (reset) done <= 1'b0;
        else done <= content_en;
        if (content_en) begin
            if (write_en) mem[addr0] <= write_data;
            else read_data <= mem[addr0];
        end
    end
endmodule
