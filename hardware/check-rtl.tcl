# Reuse the production kernel. A smaller pointer depth bounds the simulator's
# AXI memory image. It changes the testbench memory allocation only.
set root [file normalize [file join [file dirname [info script]] ..]]
set out [file join $root build packed-cosim]
file mkdir $out
set f [open [file join $root hardware bonsai.cpp]]
set source [read $f]; close $f
if {[regsub {depth=134217728} $source {depth=4096} source] != 1} {error "unexpected AXI depth"}
set f [open [file join $out bonsai.cpp] w]; puts $f $source; close $f
open_project -reset [file join $out project]
set_top bonsai
add_files [file join $out bonsai.cpp] -cflags "-std=gnu++17"
add_files -tb [file join $root hardware check-packed.cpp] -cflags "-std=gnu++17"
open_solution -reset kernel -flow_target vivado
set_part xck26-sfvc784-2LV-c
create_clock -period 10
config_interface -m_axi_addr64
set ::env(BONSAI_TEST_GGUF) [file join $root assets ternary-bonsai-2.5-27b-q2_0.gguf]
set ::env(BONSAI_TEST_TRITS) [file join $root assets bonsai-trit-v1.bin]
csynth_design
cosim_design -rtl verilog -tool xsim
exit
