# Autonomous Ternary Bonsai 1.7B decoder for Kria KV260

The FPGA consumes prompt IDs, maintains the KV cache for 28 Qwen3 layers,
computes the tied vocabulary head, takes argmax and feeds the resulting ID
back into the next step. The ARM or build PC can tokenize and display text.
Weights and the KV cache stay in the board's 2 GiB no-map DDR reservation.
The compiled context limit is 256 tokens, including the prompt. Chat uses
the checkpoint's Qwen chat delimiters with reasoning disabled and greedy
decoding. The accelerator recognizes the checkpoint's end-of-generation IDs.

Four 128-bit AXI ports handle consecutive quarters of each projection. Each
tile contains 16 output rows. For each 64-input block, the stream supplies
two words of FP16 scales and sixteen words of ternary codes. Integer dot
products and groupwise scaled floating-point reductions run as the weights
arrive. The image holds a row-major copy of the tied embedding table for
direct token lookup. Shared query heads reuse a contiguous K/V history from
DDR. Position-dependent YaRN rotations are precomputed for this checkpoint.

## Run

On the board with the firmware active, the standalone demo uses the ARM for
tokenization and I/O. No weight server or PC is required.

```sh
cd ~/bonsai-kv260/small
./demo.py chat
./demo.py chat 'What is 2 + 2? Answer with just the number.'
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

Use the repository's pinned llama.cpp source and the Xilinx 2026.1 tools.
The `host` and `kv260` llama.cpp builds supply the tokenizer and reference
libraries. Install NumPy and the Python dependencies of that revision's
`gguf-py` package. The image packer verifies the checkpoint hash, all
projection weight codes and scales, and the layout of all 28 layers.

```sh
./fetch.sh llama
./small/fetch.sh
./build.sh host
./build.sh kv260
python3 small/pack.py
./small/build-hw.sh
./small/deploy.sh ubuntu@BOARD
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
all heads at positions 0, 31, 34 and 255 against a double-precision reference.
The default implementation clock is 185 MHz. Vivado checks post-route
setup and hold slack before the packaging step. Deploy
verifies hashes on the board before switching the overlay. Re-select the
overlay after reboot using `sudo ./activate.sh` in the installed directory.
