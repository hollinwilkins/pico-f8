# FPGA build check for the whole console (milestone 3, P6; investigation
# M3-I8): synthesise, place and route pf8_console for the KV260's chip at
# 100 MHz, out of context, and write the size and timing reports. Run by
# hw/console/fpga/build.sh.
#
#   vivado -mode batch -source build.tcl -tclargs <cv32e40p.f> <gpu_core.sv> <repo root> <out dir> [explore]
#
# With "explore", placement and routing work harder at timing (Vivado's
# Explore directives, and physical optimisation after placing and routing).
lassign $argv flist core_sv root out effort
file mkdir $out

# The KV260's chip: the K26 module's Zynq UltraScale+ (xck26), speed grade -2LV.
set part xck26-sfvc784-2LV-c

# CV32E40P's files, from the list CMake made: the core's own, with our FPU
# wrapper and our clock gate (no gate: rtl/cv32e40p_clock_gate.sv) in it,
# exactly as the simulation reads them.
set files {}
set incs {}
foreach line [split [read [open $flist]] "\n"] {
    set line [string trim $line]
    if {$line eq "" || [string match "//*" $line]} continue
    if {[string match "+incdir+*" $line]} { lappend incs [string range $line 8 end]; continue }
    lappend files $line
}
set fpga $root/hw/console/fpga
set rtl  $root/hw/console/rtl
set gpu  $root/hw/gpu/rtl
lappend files $fpga/pf8_ram2p_xpm.sv \
    $rtl/pf8_bus.sv $rtl/pf8_mmio.sv $rtl/pf8_console_core.sv $rtl/pf8_console.sv \
    $gpu/pf8_fifo.sv $gpu/pf8_ram.sv $gpu/pf8_gpu.sv $gpu/pf8_gpu_single.sv $core_sv
read_verilog -sv $files

# "Out of context": the console as a block that will sit inside a larger
# design (M5's, with the ARM side). Its ports become internal wires, not
# chip pins.
synth_design -top pf8_console -part $part -mode out_of_context -include_dirs $incs

# One clock, 10 ns = 100 MHz.
create_clock -name clk -period 10.0 [get_ports clk]

# On the board the clock comes from the ARM side through a global clock
# buffer, as every clock on this chip does. Out of context there is no
# buffer, and Vivado takes the clk port as arriving with no delay, which is
# not what the chip will do. HD.CLK_SRC says the port is driven by a global
# buffer, so the clock is timed as it will be on the chip.
set_property HD.CLK_SRC BUFGCE_X0Y0 [get_ports clk]

if {$effort eq "explore"} {
    opt_design -directive Explore
    place_design -directive Explore
    phys_opt_design -directive AggressiveExplore
    route_design -directive Explore
    phys_opt_design -directive AggressiveExplore
} else {
    opt_design
    place_design
    route_design
}

report_utilization       -file $out/utilization.txt
report_utilization -hierarchical -hierarchical_depth 2 -file $out/utilization_hier.txt
report_timing_summary    -file $out/timing.txt
report_timing -max_paths 10 -file $out/worst_paths.txt
report_ram_utilization   -file $out/ram.txt

set wns [get_property SLACK [get_timing_paths -max_paths 1 -setup]]
set whs [get_property SLACK [get_timing_paths -max_paths 1 -hold]]
puts "PF8: worst setup slack $wns ns at 10 ns (100 MHz)"
puts "PF8: worst hold slack $whs ns"
