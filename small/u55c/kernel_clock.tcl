# Match the physical kernel clock constraint to the 200 MHz scalable clock
# requested in link.cfg. The 202210.1 U55C shell supplies a 100 MHz reference.
set mmcm level0_i/ulp/ulp_ucs/inst/aclk_kernel_00_hierarchy/clkwiz_aclk_kernel_00/inst/CLK_CORE_DRP_I/clk_inst/mmcme4_adv_inst
set ref_pin [get_pins $mmcm/CLKIN1]
set out_pin [get_pins $mmcm/CLKOUT0]
set ref_clock [get_clocks -of_objects $ref_pin]
if {[llength $ref_clock] != 1 || [get_property PERIOD $ref_clock] != 10.0} {
    error "Unexpected U55C kernel reference clock on $ref_pin"
}
set kernel_clock clk_kernel_00_unbuffered_net
create_generated_clock -name $kernel_clock -source $ref_pin -multiply_by 2 $out_pin
set kernel_period [get_property PERIOD [get_clocks -of_objects $out_pin]]
if {$kernel_period != 5.0} {
    error "U55C kernel clock period is $kernel_period ns, expected 5 ns"
}
puts "U55C kernel clock constrained to $kernel_period ns on $out_pin"
