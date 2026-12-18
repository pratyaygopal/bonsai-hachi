# Autonomous Ternary Bonsai 1.7B decoder for Kria KV260

The FPGA consumes prompt IDs, maintains the KV cache for 28 Qwen3 layers,
computes the tied vocabulary head, takes argmax and feeds the resulting ID
back into the next step. The ARM or build PC can tokenize and display text.
Weights and the KV cache stay in the board's 2 GiB no-map DDR reservation.
The compiled context is the checkpoint’s full 32,768 positions. Chat uses
the checkpoint's Qwen chat delimiters with reasoning disabled and greedy
decoding. The accelerator recognizes the checkpoint's end-of-generation IDs.

Four 128-bit AXI ports handle consecutive quarters of each projection. Each
tile contains 16 output rows. For each 64-input block, the stream supplies
two words of FP16 scales and sixteen words of ternary codes. Integer dot
products and groupwise scaled floating-point reductions run as the weights
arrive. Input embeddings use the same striped table as the vocabulary head.
Each KV head keeps its first 512 positions at the existing precision. Later
positions use six-bit signed values with a BF16 scale for each group of 32
keys or values. Two query heads share each 256-position page. Softmax carries
its running maximum, numerator and denominator across all pages. Position-
dependent YaRN rotations are precomputed for all 32,768 positions.

Weights and rotations occupy 501,002,240 bytes, KV occupies 1,620,312,064
bytes, and token mailboxes occupy 1,048,592 bytes. Together they leave
25,116,656 bytes before the reserved identity page.

## Run

On the board with the firmware active, the standalone demo uses the ARM for
tokenization and I/O. No weight server or PC is required.

```sh
cd ~/bonsai-kv260/small
./demo.py chat
./demo.py chat 'What is 2 + 2? Answer with just the number.'
```

Replies stream to the terminal and default to the largest output budget
available for the current prompt. EOS ends a reply earlier. A prompt of
`P` token IDs, including chat formatting and prior turns, can produce up to
`32768 - P + 1` new IDs because the last input position predicts one further
token. Explicit `--tokens N` caps the reply. Use `-` to read a long prompt
from a file or pipe.

```sh
./demo.py --tokens 512 chat 'Explain how a transformer works.'
./demo.py chat - < question.txt
```

Use `/clear` to reset the conversation or `/exit` to quit. On the build PC,
the same launcher accepts `--board ubuntu@BOARD`. The benchmark runs two
repeats at prompt lengths 8 and 32, generates the first token during prefill,
and times the next eight decisions in one autonomous FPGA command. It checks
the generated IDs against an independent CPU llama.cpp run. A mismatch also
prints the CPU rank and logit gap for each hardware-selected ID on its actual
prefix. Clock and throughput measurements apply to one sequence.

```sh
./small/demo.py --board ubuntu@10.42.0.104 bench
./small/demo.py --bitnet-prompts --board ubuntu@10.42.0.104 bench
./small/demo.py --board ubuntu@10.42.0.104 chat
```

## Build and verify

Use the [portable RTL instructions](rtl/README.md) for the Verilog/SystemVerilog build, full-core simulation and platform integration. The commands below reproduce the original HLS build.

For a fresh host or microSD card, start with the [host setup](../docs/setup-host.md), [board setup](../docs/setup-kria.md) and [deployment guide](../docs/setup-runtime.md).

Use the repository's pinned llama.cpp source and the Xilinx 2026.1 tools.
The `host` and `kv260` llama.cpp builds supply the tokenizer and reference
libraries. Activate the Python environment from the host guide. The packer
uses the verified 32K rotary table bundled with the project. The image packer verifies the checkpoint hash, all
projection weight codes and scales, and the layout of all 28 layers.

```sh
./fetch.sh llama
./small/fetch.sh
./build.sh host
./build.sh kv260
python3 small/pack.py
./small/build-hw.sh --hls
BONSAI_HW_DIR="$PWD/build/small/hardware" ./small/deploy.sh ubuntu@BOARD
```

The two existing llama.cpp builds can be reused. The 1.7B build only needs
the 1.7B GGUF and the pinned source archive.

The board can also run the independent ARM reference. Place a copy of the
pinned `assets/bonsai-1.7b.gguf` beside `board-runner` and select
`--reference board` on the build PC. Standalone FPGA chat uses the much
smaller exported vocabulary.

`small/verify.sh` compares full-model C simulation with llama.cpp and runs
Verilog co-simulation of the production projection and attention functions.
Projection tests use original GGUF rows at widths 2,048 and 6,144 and check
all four stripes against an independent dot product. Attention tests check
all heads at positions 0, 34, 512 and 515 against a double-precision reference
using an independent six-bit encoder. Additional cases compare a 520-token
prompt and a 300-token output with llama.cpp. A synthetic full-window test
exercises the last valid position, output canary and past-end guard.
The default implementation clock is 185 MHz. Vivado checks post-route
setup and hold slack before the packaging step. Deploy
verifies hashes on the board before switching the overlay. Re-select the
overlay after reboot using `sudo ./activate.sh` in the installed directory.
