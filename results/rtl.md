# Portable RTL decoder on KV260

The test uses the same 1.7B weight image, 32,768-position layout, AXI register map and single-sequence workload as the [HLS board measurements](context32k.md). The RTL uses a frozen Verilog schedule and synthesizable SystemVerilog floating-point operators. The [RTL guide](../small/rtl/README.md) gives build and simulation commands.

## Simulation

- Icarus Verilog checked 4,096 input vectors for each of 15 arithmetic operations with clock-enable stalls. Expectations use NumPy with the FPGA's flush-to-zero arithmetic convention. The exponential check permits one binary32 ulp for finite normal outputs.
- Verilator loaded the real checkpoint, checked the past-end command guard, and issued a two-token generation command over AXI-Lite. Prompt ID 16 produced IDs 25 and 16, matching pinned llama.cpp. The output canary survived. The test took 21,699,416 simulated clocks including control transactions.
- At absolute position 513, a separate full-decoder simulation seeded the compressed entry at position 512 in every head with BF16 scale 2 and six-bit code 63 for all keys and values. Earlier entries were zero. Prompt ID 16 produced ID 99971, matching the software decoder, in 55,551,338 simulated clocks including control transactions.
- Yosys 0.33 elaborated the full hierarchy, lowered the processes and completed `check -assert` with zero reported problems.

## Physical implementation and single-sequence throughput

Vivado 2026.1 routed the KV260 design at the 185 MHz target with +0.132 ns worst setup slack, +0.010 ns worst hold slack, zero unconstrained internal endpoints and zero routing errors. The installed firmware SHA-256 is `852cfcaa6c75117fad29d85e6c650a58e69f085d0a7bddd23ca521e55cb5b52a`.

| KV260 resources | HLS reference | Portable RTL |
| --- | ---: | ---: |
| LUTs | 75,826 | 87,591 |
| Flip-flops | 92,502 | 86,881 |
| DSPs | 297 | 164 |
| Block RAM tiles | 75 | 76.5 |
| UltraRAMs | 12 | 12 |

Both images ran on the same board during the port. `small/demo.py --board BOARD --bitnet-prompts bench` runs each prompt twice with nine output IDs. The timer includes the last eight autonomous decisions. Tokenization, weight loading and the first decision are outside the decode timer.

| Prompt tokens | HLS decode tokens/s, two runs | RTL decode tokens/s, two runs | RTL mean | RTL mean prefill (s) |
| ---: | --- | --- | ---: | ---: |
| 8 | 15.5997, 15.6057 | 15.6090, 15.6050 | 15.6070 | 0.4307 |
| 32 | 13.2919, 13.2940 | 13.2926, 13.2933 | 13.2930 | 1.8786 |

All generated IDs matched the independent x86 llama.cpp oracle in both repetitions on both images. The board chat smoke test answered `4` to “What is 2 + 2?”.

The physical boundary fixture ran at absolute position 32,767 with a synthetic history. It produced ID 16 with zero history and ID 1648 after seeding position 32,766 in each head. Each full-model step took 18.443 seconds. The output canary survived and the command starting at 32,768 was rejected.
