# Bonsai demo on hft03

Open a Guacamole terminal on `hft03`. From your home directory, clone the demo branch over HTTPS.

```bash
cd ~
GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1 -b u55c-demo https://github.com/pratyaygopal/bonsai-hachi.git u55c-demo
cd u55c-demo
```

For an existing checkout on `feature/u55c-hbm` or `u55c-demo`, use `git pull --ff-only` in that checkout. The scripts also accept invocation by path from your home directory.

If you have only a copy of `demo.sh`, the same commands work. On first use it fetches the pinned Bonsai checkout, including the host and user image, over HTTPS into `build/hft03-demo` beside the script. Model preparation for inference also runs there.

## Launch chat

From the checkout, run these commands when your group has the card.

```bash
source /opt/xilinx/xrt/setup.sh
./deploy-hft.sh --tokens 128
```

The launcher prepares the model and tokenizer on first use. You can run `./deploy-hft.sh --prepare` before your slot to cache the verified four-bank weights and tokenizer without opening the device. Use `/quit` to release the card before running another command.

## Probe the assigned card

When your group has the card, run:

```bash
source /opt/xilinx/xrt/setup.sh
bash demo.sh probe
```

Look for the five HBM argument groups and `PROBE PASS bonsai_hbm`. This checks the image digest, shell interface on PCIe user function `0000:83:00.1`, live image UUID, and managed kernel. It exits before model allocation. Every hardware mode uses a private temporary executable and opens the card once. If XRT reports it is busy, quit any earlier chat with `/quit` and check the lab reservation. The probe needs a C++17 compiler and XRT development headers.

## Prepare and run the demo

```bash
bash prepare-model.sh
bash demo.sh
```

Preparation works before your card slot. It downloads the pinned GGUF checkpoint and reader, builds the packed image with the reference rotary table and verifies all three release hashes. Expect `Ready: build/small/weights.bin`. Set `BONSAI_MODEL` to an existing verified packed file to use it directly. The model digest is `bc2682f0287863809549a18e1e85921da595bf1ad4e396120a15192edac0e671`.

The demo loads the image, probes the kernel, uploads the model to HBM, reads back the uploaded bytes, and checks two independent prompts against the pinned llama.cpp model.

| Check | Prompt IDs | Expected output IDs |
| --- | --- | --- |
| Numeric smoke | `16` | `25 16` |
| Hello demo | `9707` (Hello) | `25 358` |

## Benchmark

```bash
bash demo.sh bench
# HBM spelling used in Kyle's demo
bash demo.sh banked bench
```

Both commands use Bonsai’s four-bank projection image. The banked command and chatbot prepare four checksum-verified weight files in `build/small/banked4` on first use (about 478 MiB extra). You can do this before the card slot with `bash prepare-model.sh banked`. The plain numeric demo splits the same weights in memory. The benchmark runs the two smoke tests, then two repeats at each of the 8- and 32-token prompt lengths on the same resident kernel. It checks all nine output IDs at each length and reports the mean continuation rate. Rates use elapsed host time around the kernel commands and exclude model upload and prefill. [Reference IDs](results/u55c/tokens.tsv)

## Chat

```bash
bash demo.sh chatbot
# Or set a per-reply generation limit
bash demo.sh chatbot 128
```

At `You:`, type a message. Replies stream at `Assistant:` and include first-token latency and continuation speed. The default is 32 output tokens per reply. Use 1–32768 or `max` for the remaining context. EOS ends a reply early. `/reset` clears the conversation and cached prefix, and `/quit` releases the card. The first chat downloads the checksum-verified Bonsai tokenizer and a prebuilt tokenizer wheel into the checkout. Chat needs x86-64 Linux and Python 3.10–3.12. It keeps the model in HBM between replies.

The command layout follows [Kyle’s U55C demo](https://github.com/kyleStadler1/fpga_transformer/blob/09d36bc51ed6a0db78fa675fe3d731d209149810/DEMO.md). Bonsai uses its own managed kernel, vocabulary and 32K context. [Hardware build and simulation results](results/u55c.md)
