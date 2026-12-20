# The board design for the KV260 (milestones 4 and 5): the PS, the pixel
# clock, the registers, the console's CPU and RAMs, the GPU, the display
# buffer and scanout, into a bitstream. Run by hw/board/build.sh.
#
#   vivado -mode batch -source build.tcl -tclargs <gpu_core.sv> <cv32e40p.f> <repo root> <out dir>
lassign $argv core_sv flist root out
file mkdir $out
set part xck26-sfvc784-2LV-c
create_project -in_memory -part $part

# ---- the block design: the PS and an AXI4-Lite port out of it -------------
create_bd_design ps
set ps [create_bd_cell -type ip -vlnv xilinx.com:ip:zynq_ultra_ps_e ps]
# Only what the PL uses. The PS itself was set up when the board booted;
# loading a design from Linux programs the PL only. That includes the width
# of M_AXI_HPM0_FPD, which is a PS register (AFI_FS at 0xFD61_5000) that the
# board's boot firmware sets to 128 bits: so the PL side must be 128 bits
# too. (The first build asked for 32; the PS then put each word on the lane
# of a 128-bit bus its address picks, and only words at multiples of 16
# bytes arrived.) The SmartConnect converts down to our 32-bit registers.
set_property -dict [list \
    CONFIG.PSU__USE__M_AXI_GP0 1 CONFIG.PSU__MAXIGP0__DATA_WIDTH 128 \
    CONFIG.PSU__USE__M_AXI_GP1 0 CONFIG.PSU__USE__M_AXI_GP2 0 \
    CONFIG.PSU__FPGA_PL0_ENABLE 1 CONFIG.PSU__CRL_APB__PL0_REF_CTRL__FREQMHZ 100 \
    CONFIG.PSU__USE__VIDEO 1] $ps

set sc [create_bd_cell -type ip -vlnv xilinx.com:ip:smartconnect sc]
set_property -dict [list CONFIG.NUM_SI 1 CONFIG.NUM_MI 1] $sc
connect_bd_intf_net [get_bd_intf_pins ps/M_AXI_HPM0_FPD] [get_bd_intf_pins sc/S00_AXI]

create_bd_port -dir O -type clk pl_clk
create_bd_port -dir O -type rst pl_resetn
connect_bd_net [get_bd_pins ps/pl_clk0] [get_bd_ports pl_clk] [get_bd_pins ps/maxihpm0_fpd_aclk] [get_bd_pins sc/aclk]
connect_bd_net [get_bd_pins ps/pl_resetn0] [get_bd_ports pl_resetn] [get_bd_pins sc/aresetn]

set m [create_bd_intf_port -mode Master -vlnv xilinx.com:interface:aximm_rtl:1.0 M_AXI]
set_property -dict [list CONFIG.PROTOCOL AXI4LITE CONFIG.DATA_WIDTH 32 CONFIG.ADDR_WIDTH 16 \
    CONFIG.FREQ_HZ [get_property CONFIG.FREQ_HZ [get_bd_pins ps/pl_clk0]]] $m
set_property CONFIG.ASSOCIATED_BUSIF M_AXI [get_bd_ports pl_clk]
connect_bd_intf_net [get_bd_intf_pins sc/M00_AXI] $m
assign_bd_address -offset 0xA0000000 -range 64K -target_address_space [get_bd_addr_spaces ps/Data] [get_bd_addr_segs M_AXI/Reg]

foreach p {dp_live_video_in_hsync dp_live_video_in_vsync dp_live_video_in_de} {
    create_bd_port -dir I $p
    connect_bd_net [get_bd_ports $p] [get_bd_pins ps/$p]
}
create_bd_port -dir I -from 35 -to 0 dp_live_video_in_pixel1
connect_bd_net [get_bd_ports dp_live_video_in_pixel1] [get_bd_pins ps/dp_live_video_in_pixel1]
create_bd_port -dir I -type clk dp_video_in_clk
set_property CONFIG.FREQ_HZ 74250000 [get_bd_ports dp_video_in_clk]
connect_bd_net [get_bd_ports dp_video_in_clk] [get_bd_pins ps/dp_video_in_clk]

validate_bd_design
puts "PF8: address map"
foreach s [get_bd_addr_segs -of [get_bd_addr_spaces ps/Data]] { puts "PF8:   $s [get_property OFFSET $s] [get_property RANGE $s]" }
save_bd_design
set bd [get_files ps.bd]
generate_target all $bd
read_verilog [make_wrapper -files $bd -top]

# ---- our modules, and the whole build ---------------------------------------
# CV32E40P's files, from the list CMake made for the simulation (with our FPU
# wrapper and clock gate), as the console's own FPGA check reads them.
set files {}
set incs {}
foreach line [split [read [open $flist]] "\n"] {
    set line [string trim $line]
    if {$line eq "" || [string match "//*" $line]} continue
    if {[string match "+incdir+*" $line]} { lappend incs [string range $line 8 end]; continue }
    lappend files $line
}
set gpu     $root/hw/gpu/rtl
set video   $root/hw/video/rtl
set console $root/hw/console
set board   $root/hw/board/rtl
# The console's two-port RAM is pf8_ram2p_xpm.sv here, the UltraRAM body
# (milestone 3, P6), instead of the simulation's pf8_ram2p.sv.
lappend files $gpu/pf8_fifo.sv $gpu/pf8_ram.sv $gpu/pf8_gpu.sv $core_sv \
    $video/pf8_dispbuf.sv $video/pf8_scanout.sv \
    $console/fpga/pf8_ram2p_xpm.sv $console/rtl/pf8_bus.sv $console/rtl/pf8_mmio.sv \
    $console/rtl/pf8_console_core.sv \
    $board/pf8_board_regs.sv $board/pf8_board_core.sv $board/pf8_board.sv
read_verilog -sv $files
synth_design -top pf8_board -part $part -include_dirs $incs

# pl_clk0: the PS block's own constraint says 96.97 MHz, the nearest its
# settings can make to the 100 MHz asked for from the clock the block
# design assumes. The board's boot firmware actually makes 100 MHz (R8,
# section 6), so time the design at 10 ns: the same clock, a stricter
# period. The pixel clock is derived from it through the MMCM.
set pl_clk [get_clocks -of [get_pins ps/ps_i/ps/inst/pl_clk0]]
set src [get_property SOURCE_PINS $pl_clk]
create_clock -name [get_property NAME $pl_clk] -period 10.0 [get_pins $src]
# The two clocks only meet through the display buffer's RAM and its
# handshake, and the synchronisers for video_on and locked.
set_clock_groups -asynchronous -group [get_clocks -of [get_pins ps/ps_i/ps/inst/pl_clk0]] \
    -group [get_clocks -of [get_pins mmcm/CLKOUT0]]
opt_design
place_design
route_design
report_utilization -file $out/utilization.txt
report_utilization -hierarchical -hierarchical_depth 3 -file $out/utilization_hier.txt
report_timing_summary -file $out/timing.txt
report_timing -max_paths 10 -file $out/worst_paths.txt
report_clocks -file $out/clocks.txt
report_ram_utilization -file $out/ram.txt
puts "PF8: clocks"
foreach c [get_clocks] { puts "PF8:   [get_property NAME $c] [get_property PERIOD $c] ns" }
puts "PF8: worst setup slack [get_property SLACK [get_timing_paths -max_paths 1 -setup]] ns"
puts "PF8: worst hold slack [get_property SLACK [get_timing_paths -max_paths 1 -hold]] ns"
write_bitstream -force $out/pf8.bit
