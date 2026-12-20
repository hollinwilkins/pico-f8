# FPGA build check for the GPU (milestone 2, P7): synthesise, place and
# route the GPU on its own (pf8_gpu_single: with its display buffer) for
# the KV260's chip at 100 MHz, and write the size and timing reports.
# Run by hw/gpu/fpga/build.sh.
#
#   vivado -mode batch -source build.tcl -tclargs <gpu_core.sv> <rtl dir> <out dir>
set core_sv [lindex $argv 0]
set rtl     [lindex $argv 1]
set out     [lindex $argv 2]
file mkdir $out

# The KV260's chip: the K26 module's Zynq UltraScale+ (xck26), speed grade -2LV.
set part xck26-sfvc784-2LV-c

read_verilog -sv [list $rtl/pf8_fifo.sv $rtl/pf8_ram.sv $rtl/pf8_gpu.sv $rtl/pf8_gpu_single.sv $core_sv]

# "Out of context": the GPU alone, as a block that will sit inside a larger
# design later. Its ports become internal wires, not chip pins.
synth_design -top pf8_gpu_single -part $part -mode out_of_context

# One clock, 10 ns = 100 MHz.
create_clock -name clk -period 10.0 [get_ports clk]

opt_design
place_design
route_design

report_utilization       -file $out/utilization.txt
report_utilization -hierarchical -file $out/utilization_hier.txt
report_timing_summary    -file $out/timing.txt
report_timing -max_paths 5 -file $out/worst_paths.txt
report_ram_utilization   -file $out/ram.txt

set wns [get_property SLACK [get_timing_paths -max_paths 1 -setup]]
puts "PF8: worst setup slack $wns ns at 10 ns (100 MHz)"
