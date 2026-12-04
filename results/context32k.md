# Ternary Bonsai 1.7B at its 32,768-position limit

The pinned GGUF declares `qwen3.context_length = 32768`. The KV260 uses all
of those positions and retains earlier pages when a new page fills. The
packed weights, rotation table, KV cache and token mailboxes fit inside the
existing 2 GiB FPGA memory reservation.
The first 512 cache positions per head keep the checkpoint computation's
FP16-rounded keys and values. Later entries use six-bit group quantization
with a BF16 scale per 32 components. This makes the extended cache lossy.

Vivado closed the 185 MHz implementation at +0.129 ns setup and +0.010 ns
hold slack with zero unconstrained internal endpoints and zero routing
errors. The design uses 75,826 LUTs, 92,502 registers, 75 block RAM tiles,
12 UltraRAMs and 297 DSPs. The board's installed bitstream SHA-256 is
`fa3bc516f86ff7862cb6f18e5a6595ce3ebc39310aeb6ae3c1d043aa2bd28c21`.
The packed weight and rotation image SHA-256 is
`bc2682f0287863809549a18e1e85921da595bf1ad4e396120a15192edac0e671`.

## Verification

Full-model C simulation and llama.cpp agreed on the 520-token numeric
prompt, the 300-token continuation and the 771-token archive retrieval
prompt. Projection Verilog co-simulation passed at input widths 2,048
and 6,144. Attention Verilog co-simulation checked all 2,048 outputs at
positions 0, 34, 512 and 515. Maximum absolute error against the independent
double-precision calculation was below 1.5e-7.

A deterministic driver fixture exercised every input and output slot,
including a 32,768-token input with one output and a one-token input with
32,768 outputs. It checked token order through successive accelerator
commands. The on-board model measurements below use actual greedy generation.

## Physical KV260 measurements

The timer covers one sequence and excludes tokenization and initial loading
of the weights. The first decision belongs to prefill. The decode column
times the remaining output decisions, including EOS when generated.

| Input | Prompt tokens | Total output IDs | Prefill (s) | Decode tokens/s |
| --- | ---: | ---: | ---: | ---: |
| BitNet numeric profile, two-run mean | 8 | 9 | 0.431 | 15.609 |
| BitNet numeric profile, two-run mean | 32 | 9 | 1.879 | 13.294 |
| Long continuation | 32 | 300 | 1.879 | 6.986 |
| Extended numeric prompt | 520 | 9 | 89.744 | 3.261 |
| Archive retrieval | 771 | 3 | 181.888 | 2.241 |

Every ID in these seven runs matched x86 llama.cpp. The 300-ID sequence
has SHA-256 `a4dacf344f68a4b6345636ad621b0abe60c5401f739800b78e82550034b397ae`
when serialized as little-endian unsigned 32-bit integers. The archive
prompt placed the access word `MANGO` in the compressed part of the history.
The FPGA returned that word, then EOS.

At position 32,767, the real FPGA took 18.442 seconds for a full model
step with a synthetic zero history and selected ID 16. In a second run a
nonzero KV value was planted at position 32,766 in each head. The board
selected ID 1648 in 18.442 seconds, again matching full-model C simulation.
The output canary survived and the FPGA rejected a call at position 32,768.
These checks exercise the full address range. The longest natural-language
prompt processed end to end in these measurements was 771 tokens.
