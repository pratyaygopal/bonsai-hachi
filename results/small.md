# Ternary Bonsai 1.7B on the physical KV260

The group-64 GGUF is pinned at revision
`40e40ecfe50bdfab51628042b1f8f4e97f08acd0`. The DDR image is
571,717,632 bytes, including a separate copy of the tied embeddings for
direct token lookup. Per generated token the four ports read 483,729,408
bytes of dense weights across 197 projections. All inference runs in the
FPGA. The benchmark measures elapsed time on the ARM around an autonomous
eight-token continuation. It excludes weight initialization, prompt
processing and the first output decision. Rates are for one sequence.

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
