# Packed Bonsai build

The `bonsai-trit` overlay hardcodes the mapping from a base-3 byte to five
weight codes. Each 64-weight block carries 13 code bytes and the original
16-bit scale. All model evaluations still depend on their real input tokens.

## Correctness and implementation

An independent inverse conversion compared all **399,974,400 blocks** from
401 projection tensors byte for byte against the locked GGUF. This covered
25,598,361,600 weights and every FP16 scale. The packed asset's SHA-256 is
pinned in [sources.env](../sources.env).

Vitis C/RTL co-simulation passed for both formats at input widths 5,120,
6,144 and 17,408. For seven real rows per width, the two RTL paths returned
bit-identical FP32 results and agreed with the independent numerical reference.
The simulator also timed the same seven-row work on one engine using its
AXI memory model.

| Projection input width | Native cycles | Packed cycles |
| ---: | ---: | ---: |
| 5,120 | 2,440 | 2,335 |
| 6,144 | 2,782 | 2,656 |
| 17,408 | 6,544 | 6,187 |

Vivado 2026.1 routed the complete four-engine K26 design at 100 MHz with
+2.546 ns setup slack, +0.010 ns hold slack and zero unconstrained internal
endpoints. It uses 23,434 LUTs, 26,452 registers, 80 BRAM tiles and 76 DSPs.
The deployable bitstream SHA-256 is
`730527edafb1022f308f345bd044b00f4981f081f0368c82e7df79ecfd1c13dc`.

To reproduce the kernel co-simulation, use the original Kria checkout and pack the weights there. [Kria sources and setup](https://github.com/pratyaygopal/bonsai-hachi/tree/5eb3055)

```sh
mkdir -p build/packed-cosim
(cd build/packed-cosim && /tools/Xilinx/2026.1/Vitis/bin/vitis-run --mode hls --tcl ../../hardware/check-rtl.tcl)
```

## Per-token weight traffic

The pinned llama.cpp evaluation callback recorded all 401 projection names
in execution order. Applying the runtime's whole-matrix cache admission
to that trace reproduces the [physical native run's](fpga.md) warm transfer
count exactly. The same model order and DDR allocation give the following
payloads per regular decode step.

| Quantity | Native Q2_0 | Packed |
| --- | ---: | ---: |
| All dense projections | 7,199,539,200 B | 5,999,616,000 B |
| Resident in PL-addressable DDR | 2,113,044,480 B | 2,113,536,000 B |
| Fetched externally | 5,086,494,720 B | 3,886,080,000 B |
| Ideal 1 Gb/s transfer time | 40.69 s | 31.09 s |

The packed path transfers 23.60% fewer bytes on a warm decode step.

## Physical KV260 transfer benchmark

The PC streamed the warm request sequence over the 1 Gb/s direct link.
The board ran the production weight reader into a private Linux RAM buffer.
It checked the first and last eight bytes of each tile against values read
independently from the checkpoint or its verified packed file. The timer
covered all requests, reads, copies and checks after connection setup.
The four runs used native, packed, packed and native order.

| Encoding | Requests per run | First run | Second run | Mean |
| --- | ---: | ---: | ---: | ---: |
| Native Q2_0 | 899 | 43.822 s | 43.652 s | 43.737 s |
| Packed | 821 | 33.572 s | 33.399 s | 33.486 s |

Packing saved **10.25 s (23.4%)** in the weight-transfer portion of one
warm decode. The board also verified the entire packed microSD file against
its pinned SHA-256 and read three standalone tiles successfully.

The packed bitstream and ARM binaries were staged and hash-verified on the
KV260. Another terminal chat held the FPGA throughout these measurements.
Full-model generation with the packed overlay still needs an on-board
benchmark. The most recent complete decode measurement used the native
overlay and averaged 48.74 s/token over two steps.
