set root [file normalize [file join [file dirname [info script]] ..]]
open_project -reset [file join $root build pl hls]
set_top bonsai
add_files [file join $root hardware bonsai.cpp] -cflags "-std=gnu++17"
open_solution -reset kernel -flow_target vivado
set_part xck26-sfvc784-2LV-c
create_clock -period 10
config_interface -m_axi_addr64
csynth_design
export_design -format ip_catalog -vendor bonsai.local
exit
