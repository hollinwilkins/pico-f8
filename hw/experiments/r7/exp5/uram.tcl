# M3-I6: build r7_uram alone for the KV260's chip at 100 MHz and report
# what memory it became and whether it meets timing.
#   vivado -mode batch -source uram.tcl -tclargs <uram.sv> <out dir>
set src [lindex $argv 0]
set out [lindex $argv 1]
file mkdir $out
read_verilog -sv $src
synth_design -top r7_uram -part xck26-sfvc784-2LV-c -mode out_of_context
create_clock -name clk -period 10.0 [get_ports clk]
opt_design
place_design
route_design
report_utilization -file $out/uram_util.txt
report_timing -max_paths 3 -file $out/uram_timing.txt
puts "PF8: worst setup slack [get_property SLACK [get_timing_paths -max_paths 1 -setup]] ns at 10 ns"
