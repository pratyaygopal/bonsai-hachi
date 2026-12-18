# Ternary Bonsai on Kria KV260 and Alveo U55C

The **1.7B decoder** runs the complete greedy generation loop on the FPGA
with the model's full **32,768-position context**. Chat streams output until
EOS or the context limit. The 185 MHz KV260 averaged **15.61 decode tokens/s
after 8 prompt tokens** and **13.29 after 32**. BitNet RC7 measured 9.48 and
8.47 tokens/s on the same numeric benchmarks.

[Build and chat instructions](small/README.md) · [32K board results](results/context32k.md) ·
[Earlier 256-position build](results/small.md)

The default [portable RTL decoder](small/rtl/README.md) builds from Verilog and SystemVerilog. On the KV260 it sustained **15.607 and 13.293 decode tokens/s** on the 8- and 32-token profiles. The core uses 164 DSPs and 87,591 LUTs. [RTL verification and board results](results/rtl.md)

## Alveo U55C

The U55C build runs the 1.7B decoder with four 256-bit projection readers on independent HBM channels. It uses XRT for weight loading and generation. [Hardware image, build and run instructions](small/u55c/README.md)

When your group has the U55C on `hft03`, open its Guacamole terminal and run:

```bash
GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1 -b feature/u55c-hbm https://github.com/pratyaygopal/bonsai-hachi.git
cd bonsai-hachi
./deploy-hft.sh
```

For Kyle’s staged HFT workflow, run `bash prepare-model.sh`, `bash demo.sh probe`, then `bash demo.sh chatbot 128`. The one-command launcher prepares the model and tokenizer, checks the card, then opens a multi-turn terminal chat. Type a message at `You>`. Replies stream as text and default to 128 tokens each. Use `./deploy-hft.sh --tokens 512` for longer replies, `/clear` to start a new conversation, and `/exit` to leave.

## Set up Bonsai 1.7B on KV260 from a fresh clone

1. [Prepare the Linux host and build the FPGA image](docs/setup-host.md). Fetch the pinned 1.7B checkpoint, run simulation, and synthesize the 185 MHz accelerator.
2. [Prepare the KV260](docs/setup-kria.md). Boot Ubuntu, connect over SSH, and verify the 2 GiB DDR reservation. A board already configured for BitNet can reuse that reservation.
3. [Deploy and run chat](docs/setup-runtime.md). Install the verified overlay, run a one-question smoke test, and check generated tokens against llama.cpp.

Repo-local agent skills cover [Kria SSH and direct Ethernet](.agents/skills/ssh-kria/SKILL.md) and [Bonsai build, deployment and verification](.agents/skills/bonsai-kv260/SKILL.md).

## Ternary Bonsai 2.5 27B

This project runs the pinned Prism ML 27B GGUF on the physical KV260 with
a custom FPGA accelerator. Four projection engines handle Q2_0 matrix
multiplication, with ARM running the remaining model operations. The PC
and standalone ARM implementations also remain available as references.
[Model card](https://huggingface.co/prism-ml/Ternary-Bonsai-2.5-27B-GGUF) ·
[Source and checkpoint lock](sources.env)

The previous native Q2_0 overlay generated
`Paris.` then EOS, averaging **48.74 seconds per decode step** with weights
served over the direct Ethernet link. The resident BitNet baseline is
9.499 tokens/s. The new `bonsai-trit` overlay hardcodes a lossless ternary
decoder for this checkpoint. Replaying a warm decode's weight requests on
the KV260 reduced average Ethernet transfer time from **43.74 s to 33.49 s**.
The new overlay's full-model decode speed is pending. See the
[packed build and transfer measurements](results/packed.md).

## Run the FPGA demo

If the packed build was staged, exit any active FPGA chat using `/exit`,
then activate the new firmware from the build PC.

```sh
ssh -t ubuntu@10.42.0.104 'cd ~/bonsai-kv260 && sudo ./hardware/activate.sh'
```

Launch chat from the repository on the build PC with the board connected over direct Ethernet.

```sh
./runtime/weight-stream.py ubuntu@10.42.0.104 chat
```

To use the board's microSD as the weight source, connect over SSH.

```sh
ssh -t ubuntu@10.42.0.104 'cd ~/bonsai-kv260 && ./run.sh fpga chat'
```

Use `/exit` to leave chat. Replace `chat` with `bench` for the greedy decode
benchmark. See the [hardware build, deployment and performance limits](fpga.md)
and [physical FPGA measurements](results/fpga.md).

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

## ARM CPU reference on the KV260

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
