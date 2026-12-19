# Bonsai 1.7B on the Alveo U55C

Run streaming chat from a Guacamole terminal on `hft03`. The branch includes the U55C hardware image. The first launch downloads and verifies the model and tokenizer, then loads the image through XRT. You need x86-64 Python 3.10–3.12, a C++17 compiler, and the lab's XRT installation.

## Start chat on hft03

For a new checkout, start in your home directory.

```bash
cd ~
GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1 -b u55c-demo https://github.com/pratyaygopal/bonsai-hachi.git u55c-demo
cd ~/u55c-demo
source /opt/xilinx/xrt/setup.sh
./deploy-hft.sh --tokens 128
```

If you already have the demo in `~/bonsai-hachi` on `feature/u55c-hbm` or `u55c-demo`, update it in place to reuse your downloaded model.

```bash
cd ~/bonsai-hachi
git pull --ff-only
source /opt/xilinx/xrt/setup.sh
./deploy-hft.sh --tokens 128
```

At `You:`, type your question. `--tokens 128` caps each reply at 128 generated tokens. Set a different limit on each launch, or use `--tokens max` for the remaining context. Use `/reset` for a new conversation and `/quit` to release the card.

## Prepare, probe, and benchmark

| When | Command | Expected result |
| --- | --- | --- |
| Before your card slot | `./deploy-hft.sh --prepare` | Prepares the packed model, four HBM weight files, and chat tokenizer without opening the card |
| At the start of your slot | `bash demo.sh probe` | Reports the five HBM argument groups and `PROBE PASS bonsai_hbm` |
| To check inference | `./deploy-hft.sh --smoke` | Prints `Numeric smoke PASS` and `Hello demo PASS` |
| To measure decode speed | `bash demo.sh banked bench` | Checks the outputs and reports mean tokens/s at prompt lengths 8 and 32 |

Run one card command at a time. If XRT reports `Device or resource busy`, exit any chat you still have open with `/quit` and check who has the current card slot.

[Full HFT runbook](DEMO.md) · [U55C build and simulation](small/u55c/README.md) · [Hardware image and results](results/u55c.md)
