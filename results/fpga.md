# Physical KV260 FPGA measurements

These measurements use the pinned text-only Ternary Bonsai 2.5 27B Q2_0 GGUF
on the KV260 revB, Ubuntu 22.04.4. Vivado and Vitis HLS 2026.1 targeted
`xck26-sfvc784-2LV-c`. The four-engine overlay loaded into slot 0 and exposed
a 256 KiB UIO control aperture at 0xa4000000.

| Routed build | Result |
| --- | ---: |
| PL clock constraint | 100 MHz |
| Worst setup / hold slack | +2.715 / +0.010 ns |
| Unconstrained internal endpoints | 0 |
| CLB LUTs / registers | 21,523 / 25,663 |
| Block RAM tiles / DSPs | 66 / 68 |

The deployed `bonsai-projection.bit.bin` SHA-256 is
`6d92b92fb6698a70611cc48c6259e537c55ecbc024d7d92e63854aad281ae1b2`.

## Projection correctness and latency

The board test calculates two independent Q8_0 activation columns against
4,101 real rows per tensor, crossing the 4,096-row tile boundary. The
reference is the pinned ggml ARM Q2_0 kernel. Each warm test exercises the
on-board weight cache. Values below are single-run wall times for 8,202 row
outputs including activation packing, hardware dispatch and result readback.

| Tensor | Inputs | Single engine, warm | Four engines, warm | Max absolute error against ARM |
| --- | ---: | ---: | ---: | ---: |
| blk.0.attn_gate.weight | 5,120 | 26.95 ms | 7.68 ms | 0.00000122 |
| blk.0.ffn_down.weight | 17,408 | 60.66 ms | 16.30 ms | 0.00000573 |
| blk.0.ssm_out.weight | 6,144 | 29.68 ms | 8.42 ms | 0.00000382 |

The four-engine test issued 96 hardware launches. Cold passes also matched.
The first cold pass includes opening the device and mapping 2 GiB. Its time
is sensitive to board state and storage activity.

## End-to-end generation

The PC reference greedily completes `The capital of France is` with
` Paris.` then EOS. The single-engine standalone FPGA prototype generated
the same first token from microSD. Five-token prompt evaluation took
580.975 s. That test was stopped during the following step to install the
four-engine overlay. The historical standalone ARM CPU run is recorded in
[the CPU measurements](kv260.md).

The four-engine overlay generated ` Paris.` followed by EOS over the direct
Ethernet weight stream. All 401 Q2_0 projections ran on the FPGA for each of
the three model evaluations. Across prefill and the two autoregressive steps,
the driver reported 1,203 projection operations and 34,588 engine launches.
The host sent 17,372,528,640 bytes, matching the driver's staged-byte counter.
Resident weights supplied another 4,226,088,960 bytes. After prefill, each
decode step therefore reused 2,113,044,480 bytes from the FPGA's DDR cache
and fetched 5,086,494,720 bytes over the cable.

With four ARM threads and four FPGA engines, the five-token prompt took
178.108 s. Two decode steps took 237.778 s combined, giving **118.89 s/token
(0.00841 tokens/s)**. Both generated text and EOS matched the PC. The BitNet
baseline on the same physical board was 9.499 tokens/s with its resident
model.

With **one ARM worker** and all four FPGA engines enabled, the five-token
prompt took **86.023 s**. The two decode steps took **97.481 s**, averaging
**48.74 s/token (0.02052 tokens/s)**. The text, hardware launch count,
cache-hit bytes and Ethernet payload matched the four-worker run. The FPGA
launcher defaults to one ARM worker. Extra ggml workers normally spin at
the projection barrier while the board is receiving weights.

At the measured cache occupancy, the 1 Gb/s link needs at least 40.69 s
to deliver the 5.086 GB per decode step, even with zero protocol overhead.
The two-step rate applies to this prompt, checkpoint, cache and board.

## Terminal chat

The physical KV260 answered `4` to `What is 2 + 2? Answer with just the
number.` in both standalone microSD mode and PC-served weight mode, using
one output token and the embedded chat template. The PC reference also
answered `4`. Both board sessions exited normally via `/exit`.

With upstream prompt checkpointing, the verified microSD run performed
798 projections and staged 11,853,250,560 bytes. The final launcher disables
intermediate prompt checkpoints. Its verified Ethernet chat run completed
the same turn with 401 projections and one 7,199,539,200-byte transfer.
