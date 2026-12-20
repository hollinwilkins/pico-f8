# R3-I2: build CV32E40P with its FPU alone for the KV260's chip at 100 MHz.
#   vivado -mode batch -source core.tcl -tclargs <fpu.f> <clock gate .sv> <out dir> <ADDMUL_LAT> <OTHERS_LAT> [retime]
# With "retime", synthesis may move registers through logic to balance paths.
lassign $argv flist gate out addmul others retime
set extra {}
if {$retime eq "retime"} { set extra -retiming }
file mkdir $out
set files {}
set incs {}
foreach line [split [read [open $flist]] "\n"] {
    set line [string trim $line]
    if {$line eq "" || [string match "//*" $line]} continue
    if {[string match "+incdir+*" $line]} { lappend incs [string range $line 8 end]; continue }
    lappend files $line
}
read_verilog -sv [concat $files [list $gate]]
synth_design -top cv32e40p_top -part xck26-sfvc784-2LV-c -mode out_of_context -include_dirs $incs \
    -generic FPU=1 -generic FPU_ADDMUL_LAT=$addmul -generic FPU_OTHERS_LAT=$others {*}$extra
create_clock -name clk -period 10.0 [get_ports clk_i]
opt_design
place_design
route_design
report_utilization -file $out/util.txt
report_utilization -hierarchical -hierarchical_depth 3 -file $out/util_hier.txt
report_timing -max_paths 3 -file $out/timing.txt
puts "PF8: worst setup slack [get_property SLACK [get_timing_paths -max_paths 1 -setup]] ns at 10 ns"
