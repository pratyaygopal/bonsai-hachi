set dir [file normalize [file dirname [info script]]]
set root [file normalize [file join $dir ../..]]
set out [file join $root build small]
set target projection
if {[info exists ::env(SMALL_RTL_TEST)]} {set target $::env(SMALL_RTL_TEST)}
if {$target ni {projection attention}} {error "unknown RTL fixture"}
set project [file join $out rtl-test-$target]
set part xck26-sfvc784-2LV-c
set extra ""
set standard gnu++17
if {[info exists ::env(BONSAI_U55C)]} {
    if {$target ne "projection"} {error "U55C fixture expects projection"}
    set part xcu55c-fsvh2892-2L-e
    set project [file join $root build u55c rtl-test-projection]
    set standard gnu++14
    if {$::env(BONSAI_U55C) eq "baseline"} {
        set project [file join $root build u55c rtl-test-baseline]
    } else {
        set extra -DBONSAI_U55C
    }
}
set includes $out
if {$target eq "attention"} {
    set includes [file join $out attention-fixture]
    file mkdir $includes
    set src [open [file join $out layout.h]]; set defs [read $src]; close $src
    if {[regsub {unsigned KV = [0-9]+;} $defs {unsigned KV = 0;} defs] != 1} {error "KV base absent"}
    set dst [open [file join $includes layout.h] w]; puts $dst $defs; close $dst
}
open_project -reset $project
set_top test_$target
set flags "-std=$standard -DBONSAI_RTL_TYPE $extra -I$includes -I$dir"
add_files [file join $dir ${target}.cpp] -cflags $flags
add_files -tb [file join $dir ${target}_tb.cpp] -cflags $flags
open_solution -reset kernel -flow_target vivado
set_part $part
create_clock -period 5
config_compile -pipeline_loops 0
set ::env(SMALL_GGUF) [file join $root assets bonsai-1.7b.gguf]
set ::env(SMALL_IMAGE) [file join $out weights.bin]
csim_design
csynth_design
cosim_design -rtl verilog -tool xsim
exit
