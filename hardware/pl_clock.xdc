# The board firmware supplies a nominal 100 MHz PL0 reference.
set pl0_pin [get_pins -hierarchical -filter {REF_PIN_NAME == PLCLK[0]}]
create_clock -name clk_pl_0 -period 10.000 $pl0_pin
