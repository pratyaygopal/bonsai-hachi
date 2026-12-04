set root [file normalize [file join [file dirname [info script]] ..]]
set standard [file join $root build small]
set out $standard
if {[info exists ::env(BONSAI_HW_DIR)]} {set out [file normalize $::env(BONSAI_HW_DIR)]}
file mkdir $out
open_project -reset [file join $out hls]
set_top bonsai_decode
add_files [file join $root small decoder.cpp] -cflags "-std=gnu++17 -I$standard"
open_solution -reset kernel -flow_target vivado
set_part xck26-sfvc784-2LV-c
create_clock -period 5.0
config_compile -pipeline_loops 0
config_interface -m_axi_addr64
csynth_design
export_design -format ip_catalog -vendor bonsai.local
cd $root
set record [open [file join $out hls kernel impl ip bonsai-sources.sha256] w]
puts $record [exec sha256sum small/decoder.cpp small/decoder.h build/small/layout.h]
close $record
exit
