# Ternary Bonsai 1.7B with the 256-position KV cache

The group-64 GGUF is pinned at revision
`40e40ecfe50bdfab51628042b1f8f4e97f08acd0`. The DDR image is
571,717,632 bytes, including a separate copy of the tied embeddings for
direct token lookup. Per generated token the four ports read 483,729,408
bytes of dense weights across 197 projections. All inference runs in the
FPGA. The benchmark measures elapsed time on the ARM around an autonomous
eight-token continuation. It excludes weight initialization, prompt
processing and the first output decision. Rates are for one sequence.

## 185 MHz board measurements

The FPGA generated every continuation from its own preceding output. The
two models received the same numeric prompt IDs and generated eight timed
tokens per run. They have different tokenizers. BitNet figures come from
the RC7 exp2 clean KV260 profile at 245 MHz.

| Prompt tokens | Bonsai run 1 (tok/s) | Bonsai run 2 (tok/s) | Bonsai mean (tok/s) | BitNet mean (tok/s) | Gain |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 15.7132 | 15.7012 | 15.7072 | 9.47851 | 65.7% |
| 32 | 13.3783 | 13.3774 | 13.3779 | 8.47245 | 57.9% |

Time to first token with weights loaded was 0.427 s at 8 prompt tokens
and 1.865 s at 32. The FPGA matched the x86 and ARM llama.cpp references
on all nine outputs of each numeric benchmark. The English prime-number
and planet prompts gave nearly identical throughput. For the planet prompt,
the FPGA matched the ARM reference on all nine outputs. The x86 reference
chose a different fifth token. Two separately tokenized chat questions on
the board produced `4` and `Tokyo` respectively, followed by end of generation.

The implementation shares each KV head across two query heads and
interleaves four history positions through a pipelined floating-point
accumulator. At position 31, Verilog simulation measured 107,004 cycles
in the attention fixture. All 2,048 outputs agreed with the double-precision
reference within 1.84e-7 at the four tested positions (0, 31, 34 and 255).
Projection RTL co-simulation passed at both input widths. Full-model
C simulation matched x86 llama.cpp on the two numeric benchmarks, both
English prompts, the arithmetic chat and the 255-token boundary case.

Post-route timing closed with +0.111 ns setup and +0.010 ns hold slack,
zero unconstrained internal endpoints and zero routing errors. The build
uses 73,218 LUTs (62.5%), 90,050 registers (38.4%), 294 DSPs, 60.5 block
RAM tiles and 12 UltraRAMs. The SHA-256 of the installed FPGA image is
`3950784eea6e33338f0c68bdcc186c8377ec0815d22c5badd4915058eb37c968`.

## Longer prompts

Extending the numeric benchmark with the same repeated token gave the
following physical measurements. Each continuation matched x86 llama.cpp.
At the context boundary, a 255-token prompt and two output decisions
exercised positions 254 and 255. The three on-board temperature sensors
read 31.6, 29.2 and 29.5 °C immediately afterward.

| Prompt tokens | Timed decode steps | Time to first token (s) | Decode tokens/s |
| ---: | ---: | ---: | ---: |
| 64 | 8 | 4.196 | 11.1687 |
| 96 | 8 | 7.000 | 9.5834 |
| 128 | 8 | 10.279 | 8.3929 |
| 192 | 8 | 18.256 | 6.7225 |
| 255 | 1 | 27.959 | 5.6781 |

The per-run measurements and generated IDs are in the [board results TSV](small-185mhz.tsv).

## First 175 MHz build

The first build closed timing with +0.401 ns setup and +0.010 ns hold slack.
The full-loop C simulation and the physical board both matched the CPU on the
eight-token prime-number prompt. Verilog projection co-simulation matched
the independent checkpoint reference for 128 rows at each input width.

| Prompt tokens | Decode steps per run | Board run 1 | Board run 2 |
| ---: | ---: | ---: | ---: |
| 8 | 8 | 11.4406 tok/s | 11.4403 tok/s |
| 32 | 8 | 7.9142 tok/s | 7.9155 tok/s |

The board answered `4` then EOS on the chat template. On the 32-token
planet prompt, the FPGA matched all nine tokens from the independent
llama.cpp ARM run on the KV260. The x86 llama.cpp run chose a different
fifth token. Replaying the BitNet benchmark's original numeric prompt IDs
also matched x86 on all nine outputs at both lengths, at 11.4407 and
7.9162 tok/s. All timed runs used actual greedy feedback.

The BitNet RC7 reference measured 9.479 and 8.472 tok/s at these prompt
lengths, respectively, also over eight generated tokens per decode command.
The two models have different tokenizers.
