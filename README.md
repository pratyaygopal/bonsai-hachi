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

## Compare Bonsai and BitNet

From your Bonsai checkout on `hft03`, run either model during your card slot. Both scripts use the same scenarios and CSV columns.

```bash
source /opt/xilinx/xrt/setup.sh
./bench-bonsai.sh
./bench-bitnet.sh
```

For one side-by-side report, run `./compare-hft.py` instead. It runs the two banked demos sequentially on the same U55C. The BitNet benchmark fetches Kyle’s pinned BitNet checkout into `build/bitnet-demo/`. Both launchers prepare and cache their own weights. If you already have Kyle’s demo and model, add `--bitnet-dir /path/to/bitnet-checkout` to reuse them.

| Suite | Workload | Measurements |
| --- | --- | --- |
| `numeric` | Identical 8- and 32-token ID sequences. Each model checks its own nine output IDs over two trials. | Mean tokens/s for the eight continuation tokens |
| `chat` | Short arithmetic, lookup in a 40-item prompt, a longer explanation, and a follow-up with retained history | Generated tokens, time to first token, and continuation tokens/s per reply |

By default both suites run, with two chat trials per scenario and a 32-token reply cap. The chat prompts are identical text. Each model uses its own tokenizer and can stop early at EOS. Context resets between independent chats. The follow-up inherits the explanation from the same trial.

```bash
./bench-bonsai.sh --suite numeric
./bench-bitnet.sh --suite chat --tokens 64 --chat-repeats 3
./compare-hft.py --suite chat --tokens 64 --chat-repeats 3
```

The terminal shows a side-by-side summary. Each run writes `measurements.csv` with the hostname and checkout revisions, plus individual demo logs in a new directory under `build/hft-comparison/`. Use `--output-dir ~/benchmarks` to choose another parent. Timings exclude setup and model upload. A one-token reply has no continuation rate and contributes only to the first-token average.

[Full HFT runbook](DEMO.md) · [U55C build and simulation](small/u55c/README.md) · [Hardware image and results](results/u55c.md)
