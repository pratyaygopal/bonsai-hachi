set root [file normalize [file join [file dirname [info script]] ..]]
set standard [file join $root build small]
set out $standard
if {[info exists ::env(BONSAI_HW_DIR)]} {set out [file normalize $::env(BONSAI_HW_DIR)]}
file mkdir $out
create_project -force small [file join $out routed] -part xck26-sfvc784-2LV-c
set ip [file join $out hls kernel impl ip]
if {[info exists ::env(BONSAI_HLS_IP)]} {set ip [file normalize $::env(BONSAI_HLS_IP)]}
if {[info exists ::env(BONSAI_RTL_BUILD)]} {set ip [file join $root small rtl]}
set_property ip_repo_paths $ip [current_project]
update_ip_catalog
set xdc [file join $root hardware pl_clock.xdc]
add_files -fileset constrs_1 $xdc
set_property PROCESSING_ORDER LATE [get_files $xdc]
set_property USED_IN_SYNTHESIS false [get_files $xdc]
create_bd_design system
set ps [create_bd_cell -type ip -vlnv xilinx.com:ip:zynq_ultra_ps_e:3.5 ps]
set_property -dict [list CONFIG.PSU__USE__M_AXI_GP0 1 CONFIG.PSU__USE__M_AXI_GP1 0 CONFIG.PSU__USE__M_AXI_GP2 0 \
    CONFIG.PSU__USE__S_AXI_GP2 1 CONFIG.PSU__SAXIGP2__DATA_WIDTH 128 \
    CONFIG.PSU__USE__S_AXI_GP3 1 CONFIG.PSU__SAXIGP3__DATA_WIDTH 128 \
    CONFIG.PSU__USE__S_AXI_GP4 1 CONFIG.PSU__SAXIGP4__DATA_WIDTH 128 \
    CONFIG.PSU__USE__S_AXI_GP5 1 CONFIG.PSU__SAXIGP5__DATA_WIDTH 128 \
    CONFIG.PSU__HIGH_ADDRESS__ENABLE 1 CONFIG.PSU__DDRC__MEMORY_TYPE {DDR 4} \
    CONFIG.PSU__DDRC__BUS_WIDTH {64 Bit} CONFIG.PSU__DDRC__DRAM_WIDTH {16 Bits} \
    CONFIG.PSU__DDRC__DEVICE_CAPACITY {8192 MBits} CONFIG.PSU__DDRC__ROW_ADDR_COUNT 16 \
    CONFIG.PSU__DDRC__COL_ADDR_COUNT 10 CONFIG.PSU__DDRC__BANK_ADDR_COUNT 2 CONFIG.PSU__DDRC__BG_ADDR_COUNT 1 \
    CONFIG.PSU__FPGA_PL0_ENABLE 1 CONFIG.PSU__USE__IRQ0 1 CONFIG.PSU__PSS_REF_CLK__FREQMHZ 33.333333 \
    CONFIG.PSU__CRL_APB__PL0_REF_CTRL__SRCSEL IOPLL CONFIG.PSU__CRL_APB__PL0_REF_CTRL__FREQMHZ 100] $ps
create_bd_cell -type ip -vlnv [lindex [get_ipdefs bonsai.local:*:bonsai_decode:*] end] decoder
set pll [create_bd_cell -type ip -vlnv xilinx.com:ip:clk_wiz:6.0 pll]
set mhz 185
if {[info exists ::env(BONSAI_CLK_MHZ)]} {set mhz $::env(BONSAI_CLK_MHZ)}
set_property -dict [list CONFIG.PRIM_SOURCE No_buffer CONFIG.PRIM_IN_FREQ [expr {[get_property CONFIG.FREQ_HZ [get_bd_pins ps/pl_clk0]]/1000000.0}] CONFIG.CLKOUT1_REQUESTED_OUT_FREQ $mhz CONFIG.USE_RESET false] $pll
create_bd_cell -type ip -vlnv xilinx.com:ip:proc_sys_reset:5.0 rst
create_bd_cell -type ip -vlnv xilinx.com:ip:smartconnect:1.0 regs
set_property -dict [list CONFIG.NUM_SI 1 CONFIG.NUM_MI 1] [get_bd_cells regs]
connect_bd_net [get_bd_pins ps/pl_clk0] [get_bd_pins pll/clk_in1]
set clk [get_bd_pins pll/clk_out1]
connect_bd_net $clk [get_bd_pins regs/aclk] [get_bd_pins rst/slowest_sync_clk] [get_bd_pins decoder/ap_clk] [get_bd_pins ps/maxihpm0_fpd_aclk]
connect_bd_net [get_bd_pins pll/locked] [get_bd_pins rst/dcm_locked]
connect_bd_net [get_bd_pins ps/pl_resetn0] [get_bd_pins rst/ext_reset_in]
set reset [get_bd_pins rst/peripheral_aresetn]
connect_bd_net $reset [get_bd_pins decoder/ap_rst_n] [get_bd_pins regs/aresetn]
connect_bd_intf_net [get_bd_intf_pins ps/M_AXI_HPM0_FPD] [get_bd_intf_pins regs/S00_AXI]
connect_bd_intf_net [get_bd_intf_pins regs/M00_AXI] [get_bd_intf_pins decoder/s_axi_control]
assign_bd_address -offset 0xa4000000 -range 64K -target_address_space [get_bd_addr_spaces ps/Data] [get_bd_addr_segs decoder/s_axi_control/Reg]
for {set i 0} {$i<4} {incr i} {
    set d dma$i
    set bridge [create_bd_cell -type ip -vlnv xilinx.com:ip:smartconnect:1.0 $d]
    set_property -dict [list CONFIG.NUM_SI 1 CONFIG.NUM_MI 1] $bridge
    connect_bd_net $clk [get_bd_pins $d/aclk] [get_bd_pins ps/saxihp${i}_fpd_aclk]
    connect_bd_net $reset [get_bd_pins $d/aresetn]
    connect_bd_intf_net [get_bd_intf_pins decoder/m_axi_ddr$i] [get_bd_intf_pins $d/S00_AXI]
    connect_bd_intf_net [get_bd_intf_pins $d/M00_AXI] [get_bd_intf_pins ps/S_AXI_HP${i}_FPD]
    set gp [expr {$i+2}]
    assign_bd_address -offset 0x800000000 -range 2G -target_address_space [get_bd_addr_spaces decoder/Data_m_axi_ddr$i] [get_bd_addr_segs ps/SAXIGP${gp}/HP${i}_DDR_HIGH]
}
connect_bd_net [get_bd_pins decoder/interrupt] [get_bd_pins ps/pl_ps_irq0]
validate_bd_design
save_bd_design
set bd [get_files system.bd]
set_property synth_checkpoint_mode None $bd
generate_target all $bd
add_files -norecurse [make_wrapper -files $bd -top]
set_property top system_wrapper [current_fileset]
launch_runs impl_1 -to_step write_bitstream -jobs 4
wait_on_run impl_1
if {[get_property PROGRESS [get_runs impl_1]] ne "100%"} {error "implementation failed"}
open_run impl_1
report_timing_summary -file [file join $out timing.rpt]
report_utilization -file [file join $out utilization.rpt]
foreach delay {max min} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    if {$slack eq "" || $slack < 0} {error "Timing failure ($delay): $slack"}
}
file copy -force [file join $out routed small.runs impl_1 system_wrapper.bit] [file join $out small.bit]
if {![info exists ::env(BONSAI_RTL_BUILD)]} {
    file copy -force [file join $ip bonsai-sources.sha256] [file join $out synthesized.sha256]
}
