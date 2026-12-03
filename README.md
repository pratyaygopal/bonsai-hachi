# Ternary Bonsai 2.5 27B on Kria KV260

This repository establishes a PC reference and an experimental **ARM CPU** path
for the exact [Prism ML Ternary Bonsai 2.5 27B](https://huggingface.co/prism-ml/Ternary-Bonsai-2.5-27B-GGUF)
model. It uses the text-only `Q2_0` file because upstream llama.cpp supports its
architecture and Hadamard metadata. The [source lock](sources.env) pins both the
checkpoint and runtime, including their hashes.

The physical KV260 matched the PC's first greedy token in **16 minutes 8
seconds** on microSD. See [the board result](results/kv260.md).

The board runs the model by mapping the GGUF from disk and letting Linux evict
weight pages as needed. The KV260 has 4 GiB of physical DDR and the GGUF is
7,673,194,848 bytes (7.15 GiB). It cannot stay resident, even if all of the DDR
were free. The original BitNet overlay and its 2 GiB DDR reservation are not used
by this runtime. See [the FPGA port notes](fpga.md) for the design implications.

## Build and run on the PC

Requires Linux, CMake, Ninja, a C/C++ compiler, `curl`, and roughly 10 GB of disk.

```sh
./fetch.sh
./build.sh host
./run.sh host probe
BONSAI_MAX_TOKENS=64 ./run.sh host chat
```

The probe greedily completes `The capital of France is` by one token. The
reference output is ` Paris`. The chat mode uses the GGUF's embedded template
and requests responses without a reasoning trace. Use `/exit` or Ctrl-D to exit.
See [the verified PC results](results/host.md).

## Build and run on KV260

From the PC, cross-compile using the Vivado/Vitis 2026.1 AArch64 Linux toolchain,
or set `CROSS_COMPILE` to a compatible `aarch64-linux-gnu-` prefix. The target is
ARMv8-A, suitable for the KV260's Cortex-A53 cores.

```sh
./build.sh kv260
./deploy.sh ubuntu@BOARD_IP
ssh -t ubuntu@BOARD_IP 'cd ~/bonsai-kv260 && ./run.sh kv260 probe'
```

The target needs roughly 8 GB free beyond its existing files, `rsync`, and a
working systemd user session with the cgroup v2 memory controller. Deployment
verifies both uploaded files. The probe limits memory to 1,050 MiB with no swap,
disables warm-up, and uses a small prompt and context. It can take minutes on
microSD. `./run.sh kv260 chat` offers the same terminal interface, but every
decode step may revisit gigabytes of storage. The PC is the interactive
reference for this model.
